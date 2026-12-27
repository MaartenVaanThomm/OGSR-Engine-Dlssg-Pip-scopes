// Pass "seq_textures": an animated (.seq) texture through the packet's image table and the
// module's texture set, sampled at three times. The planted fault holds the clock at 0, so the
// frame index never moves; the same comparison must see it.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "buffers.h"
#include "textures.h"
#include "vk_deferred_packet.h"

#include <array>
#include <cstdio>
#include <memory>
#include <stdexcept>

namespace
{
constexpr uint32_t kShader[] = {
#include "seq_textures_spv.h"
};

void require(VkResult result, const char* what)
{
    if (result != VK_SUCCESS)
        throw std::runtime_error(what);
}

// Sampler, set layout, pipeline and pool of the one-texel compute read.
struct Sample
{
    VkDevice device;
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkShaderModule module = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;

    explicit Sample(VkDevice device) : device(device)
    {
        const VkDescriptorSetLayoutBinding bindings[]{
            {0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr},
            {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}};
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = 2;
        setInfo.pBindings = bindings;
        require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &setLayout), "seq set layout");
        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &setLayout;
        require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &layout), "seq layout");
        VkShaderModuleCreateInfo moduleInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        moduleInfo.codeSize = sizeof(kShader);
        moduleInfo.pCode = kShader;
        require(vkCreateShaderModule(device, &moduleInfo, nullptr, &module), "seq shader");
        VkComputePipelineCreateInfo pipelineInfo{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        pipelineInfo.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
            VK_SHADER_STAGE_COMPUTE_BIT, module, "main", nullptr};
        pipelineInfo.layout = layout;
        require(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline),
            "seq pipeline");
        const VkDescriptorPoolSize sizes[]{
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1}};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = 1;
        poolInfo.poolSizeCount = 2;
        poolInfo.pPoolSizes = sizes;
        require(vkCreateDescriptorPool(device, &poolInfo, nullptr, &pool), "seq pool");
        VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocate.descriptorPool = pool;
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &setLayout;
        require(vkAllocateDescriptorSets(device, &allocate, &set), "seq set");
    }

    ~Sample()
    {
        vkDestroyDescriptorPool(device, pool, nullptr);
        vkDestroyPipeline(device, pipeline, nullptr);
        vkDestroyShaderModule(device, module, nullptr);
        vkDestroyPipelineLayout(device, layout, nullptr);
        vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
    }
};

offscreen::Outcome run(const offscreen::Device& device)
{
    // Three 4x4 frames, one colour each.
    constexpr uint32_t colours[3]{0xff0000ffu, 0xff00ff00u, 0xffff0000u};
    auto animation = std::make_shared<level_model_surface::Animation>();
    if (!vk_ui_seq::parse("10\na\nb\nc\n", animation->sequence))
        throw std::runtime_error("seq parse");
    for (uint32_t f = 0; f < 3; ++f)
    {
        auto image = std::make_shared<level_model_surface::Image>();
        image->name = animation->sequence.frames[f] + "@seq@s";
        image->width = image->height = 4;
        image->levels = 1;
        image->format = level_texture::Format::RGBA8;
        image->bytes.resize(64);
        for (size_t i = 0; i < 64; ++i)
            image->bytes[i] = static_cast<uint8_t>(colours[f] >> (i % 4 * 8));
        image->hash = level_model_surface::hashBytes(image->bytes.data(), image->bytes.size());
        animation->images.push_back(std::move(image));
    }
    auto drawn = std::make_shared<level_model_surface::Image>(*animation->images[0]);
    drawn->animation = animation;
    const std::shared_ptr<const level_model_surface::Image> texture = drawn;

    vk_deferred::PacketStorage storage;
    const auto pack = [&](uint32_t timeMs, uint32_t& index) {
        storage.reset();
        storage.setTime(timeMs);
        index = storage.modelImage(texture);
        return storage.publishImages();
    };

    // Uploaded once, from the first packet; the later times only pick an index.
    uint32_t index = 0;
    const vk_game::DeferredPacket* packet = pack(0, index);
    gamevk::Textures textures(device.physical, device.device, device.queue, device.family,
        packet->modelImageCount, level_texture::Sampler{});
    for (uint32_t i = 0; i < packet->modelImageCount; ++i)
    {
        const vk_game::DeferredModelImage& source = packet->modelImages[i];
        level_texture::Image image;
        image.id = i;
        image.width = source.width, image.height = source.height;
        image.format = static_cast<level_texture::Format>(source.format);
        image.mips.push_back({source.width, source.height, source.bytes, 16u, source.byteCount});
        textures.upload(image);
    }
    textures.seal();

    Sample sample(device.device);
    gamevk::MappedBuffer result(device.device);
    result.ensure(device.memory, 16, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true);
    const auto texel = [&](uint32_t id) {
        const VkDescriptorImageInfo image{textures.sampler(), textures.view(id),
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorBufferInfo buffer{result.buffer, 0, 16};
        VkWriteDescriptorSet writes[2]{};
        for (uint32_t i = 0; i < 2; ++i)
        {
            writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet = sample.set;
            writes[i].dstBinding = i;
            writes[i].descriptorCount = 1;
        }
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[0].pImageInfo = &image;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[1].pBufferInfo = &buffer;
        vkUpdateDescriptorSets(device.device, 2, writes, 0, nullptr);
        device.submit([&](VkCommandBuffer command) {
            vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_COMPUTE, sample.pipeline);
            vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_COMPUTE, sample.layout, 0, 1, &sample.set, 0,
                nullptr);
            vkCmdDispatch(command, 1, 1, 1);
            VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            barrier.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
            barrier.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
            barrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
            barrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
            VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            dependency.memoryBarrierCount = 1;
            dependency.pMemoryBarriers = &barrier;
            vkCmdPipelineBarrier2(command, &dependency);
        });
        result.invalidate();
        const float* value = reinterpret_cast<const float*>(result.mapped);
        uint32_t colour = 0;
        for (uint32_t c = 0; c < 4; ++c)
            colour |= (value[c] > 0.5f ? 0xffu : 0u) << (c * 8);
        return colour;
    };

    offscreen::Outcome outcome{true, offscreen::hash(nullptr, 0)};
    for (const bool stuck : {false, true})
    {
        uint32_t wrong = 0;
        for (uint32_t f = 0; f < 3; ++f)
        {
            const vk_game::DeferredPacket* next = pack(stuck ? 0u : f * 100u, index);
            outcome.passed &= next->modelImageCount == 3; // the table never changes
            const uint32_t colour = texel(index);
            wrong += colour != colours[f];
            if (!stuck)
            {
                std::printf("seq_textures: t=%u frame=%u colour=%08x\n", f * 100u, index, colour);
                outcome.digest = offscreen::hash(&colour, sizeof(colour), outcome.digest);
            }
        }
        if (stuck)
            std::printf("seq_textures: planted stuck index %s\n", wrong == 2 ? "detected" : "MISSED");
        outcome.passed &= stuck ? wrong == 2 : wrong == 0;
    }
    return outcome;
}
}

HOST_PASS(seq_textures, run);
