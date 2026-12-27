// Pass "resolve_emissive": the height-fog resolve (deferred_skyblend_PSResolve)
// over a constant G-buffer and an accumulator whose alpha is 2, -0.4, -1 and 0 in
// four columns. Ambient, environment and fog are zero, so the scene must be R4's
// combine_1 term alone: max(acc.rgb + acc.a * linear albedo, 0). The planted
// fault hands the shader alpha 0, as a resolve without the term would read it.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "buffers.h"
#include "draw_common.h"
#include "level_deferred_shader.h"
#include "n7_spv.h"
#include "prefill.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>

namespace
{
constexpr uint32_t kWidth = 64, kHeight = 16, kColumn = kWidth / 4;
constexpr float kAlpha[4]{2.f, -0.4f, -1.f, 0.f};
constexpr float kAccum[3]{0.3f, 0.2f, 0.1f};
constexpr float kAlbedo = 128.f / 255.f;

struct Limits
{
    float error = -1.f;
    uint32_t wrong = 0, control = 0;
};

Limits limits()
{
    std::ifstream file(RESOLVE_EMISSIVE_TOLERANCE);
    Limits out;
    for (std::string line; std::getline(file, line);)
    {
        std::istringstream words(line);
        std::string key;
        words >> key;
        if (key == "max_error")
            words >> out.error;
        if (key == "max_wrong_pixels")
            words >> out.wrong;
        if (key == "min_control_pixels")
            words >> out.control;
    }
    if (out.error < 0.f || !out.control)
        throw std::runtime_error("cannot read the tolerance file");
    return out;
}

// A black 1x1 environment cube.
struct BlackCube
{
    explicit BlackCube(const offscreen::Device& device) : device(device.device)
    {
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = VK_FORMAT_R8G8B8A8_UNORM;
        info.extent = {1, 1, 1};
        info.mipLevels = 1;
        info.arrayLayers = 6;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        gamevk::require(vkCreateImage(device.device, &info, nullptr, &image), "cube image");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device.device, image, &requirements);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex = gamevk::memoryType(device.memory, requirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        gamevk::require(vkAllocateMemory(device.device, &allocation, nullptr, &memory), "cube memory");
        gamevk::require(vkBindImageMemory(device.device, image, memory, 0), "cube bind");
        const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 6};
        device.submit([&](VkCommandBuffer command) {
            VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = image;
            barrier.subresourceRange = range;
            vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0,
                nullptr, 0, nullptr, 1, &barrier);
            const VkClearColorValue black{};
            vkCmdClearColorImage(command, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0,
                nullptr, 0, nullptr, 1, &barrier);
        });
        VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        viewInfo.image = image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_CUBE;
        viewInfo.format = info.format;
        viewInfo.subresourceRange = range;
        gamevk::require(vkCreateImageView(device.device, &viewInfo, nullptr, &view), "cube view");
    }
    ~BlackCube()
    {
        vkDestroyImageView(device, view, nullptr);
        vkDestroyImage(device, image, nullptr);
        vkFreeMemory(device, memory, nullptr);
    }
    BlackCube(const BlackCube&) = delete;
    BlackCube& operator=(const BlackCube&) = delete;

    VkDevice device;
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
};

offscreen::Outcome run(const offscreen::Device& device)
{
    const Limits tolerance = limits();
    const VkDevice vk = device.device;
    const BlackCube cube(device);
    const gamevk::Target id(device.physical, vk, VK_FORMAT_R32_UINT, kWidth, kHeight);
    const gamevk::Target albedo(device.physical, vk, VK_FORMAT_R8G8B8A8_UNORM, kWidth, kHeight);
    const gamevk::Target position(device.physical, vk, VK_FORMAT_R16G16B16A16_SFLOAT, kWidth, kHeight);
    const gamevk::Target accum(device.physical, vk, VK_FORMAT_R16G16B16A16_SFLOAT, kWidth, kHeight);
    const gamevk::Target sky(device.physical, vk, VK_FORMAT_R16G16B16A16_SFLOAT, kWidth, kHeight);
    const gamevk::Target scene(device.physical, vk, VK_FORMAT_R16G16B16A16_SFLOAT, kWidth, kHeight);

    level_deferred::Constants constants;
    constants.view[0] = constants.view[5] = constants.view[10] = constants.view[15] = 1.f;
    constants.projection[0] = constants.projection[5] = 1.f;
    constants.width = kWidth;
    constants.height = kHeight;
    constants.heightFog = 1u;
    gamevk::MappedBuffer uniform(vk);
    uniform.ensure(device.memory, sizeof(constants), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    std::memcpy(uniform.mapped, &constants, sizeof(constants));
    uniform.flush();

    VkSamplerCreateInfo samplerInfo{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    VkSampler sampler{};
    gamevk::require(vkCreateSampler(vk, &samplerInfo, nullptr, &sampler), "sampler");
    constexpr uint32_t images[]{16, 17, 18, 19, 20, 22, 23};
    VkDescriptorSetLayoutBinding bindings[9]{};
    bindings[0] = {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    for (uint32_t i = 0; i < 7; ++i)
        bindings[1 + i] = {images[i], VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    bindings[8] = {48, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    setInfo.bindingCount = 9;
    setInfo.pBindings = bindings;
    VkDescriptorSetLayout setLayout{};
    gamevk::require(vkCreateDescriptorSetLayout(vk, &setInfo, nullptr, &setLayout), "set layout");
    VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &setLayout;
    VkPipelineLayout layout{};
    gamevk::require(vkCreatePipelineLayout(vk, &layoutInfo, nullptr, &layout), "pipeline layout");
    const VkDescriptorPoolSize sizes[]{{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1},
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 7}, {VK_DESCRIPTOR_TYPE_SAMPLER, 1}};
    VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    poolInfo.maxSets = 1;
    poolInfo.poolSizeCount = 3;
    poolInfo.pPoolSizes = sizes;
    VkDescriptorPool pool{};
    gamevk::require(vkCreateDescriptorPool(vk, &poolInfo, nullptr, &pool), "pool");
    VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    allocate.descriptorPool = pool;
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &setLayout;
    VkDescriptorSet set{};
    gamevk::require(vkAllocateDescriptorSets(vk, &allocate, &set), "set");

    const VkDescriptorBufferInfo buffer{uniform.buffer, 0, sizeof(constants)};
    const VkImageView views[]{id.sampledView(), albedo.sampledView(), position.sampledView(), accum.sampledView(),
        sky.sampledView(), cube.view, cube.view};
    VkDescriptorImageInfo infos[8]{};
    VkWriteDescriptorSet writes[9]{};
    for (uint32_t i = 0; i < 9; ++i)
    {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = set;
        writes[i].dstBinding = bindings[i].binding;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = bindings[i].descriptorType;
    }
    writes[0].pBufferInfo = &buffer;
    for (uint32_t i = 0; i < 7; ++i)
    {
        infos[i] = {VK_NULL_HANDLE, views[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        writes[1 + i].pImageInfo = &infos[i];
    }
    infos[7].sampler = sampler;
    writes[8].pImageInfo = &infos[7];
    vkUpdateDescriptorSets(vk, 9, writes, 0, nullptr);

    const VkFormat color[1]{VK_FORMAT_R16G16B16A16_SFLOAT};
    gamevk::PipelineDesc desc;
    desc.vertex = {n7_spv::deferred_VSMain, "VSMain"};
    desc.pixel = {n7_spv::deferred_skyblend_PSResolve, "PSResolve"};
    desc.layout = layout;
    desc.colors = color;
    const VkPipeline pipeline = gamevk::graphicsPipeline(vk, desc);

    // Four accumulator columns (RGBA) over one albedo colour.
    using Columns = std::array<std::array<float, 4>, 4>;
    const auto render = [&](const std::array<float, 3>& colour, const Columns& columns) {
        const auto colorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        const auto readLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        constexpr raster_fixture::Rect all{0, 0, kWidth, kHeight};
        device.submit([&](VkCommandBuffer command) {
            for (const gamevk::Target* target : {&id, &albedo, &position, &accum, &sky, &scene})
                target->transition(command, VK_IMAGE_LAYOUT_UNDEFINED, colorLayout);
            VkClearValue one{}, grey{}, depth{}, black{};
            one.color.uint32[0] = 1;
            grey.color = {{colour[0], colour[1], colour[2], 0.f}};
            depth.color = {{0.f, 0.f, 1.f, 0.f}};
            prefill::apply(command, id, {{all, one}});
            prefill::apply(command, albedo, {{all, grey}});
            prefill::apply(command, position, {{all, depth}});
            prefill::apply(command, sky, {{all, black}});
            prefill::apply(command, scene, {{all, black}});
            VkClearValue value[4]{};
            prefill::Fill column[4]{};
            for (uint32_t c = 0; c < 4; ++c)
            {
                value[c].color = {{columns[c][0], columns[c][1], columns[c][2], columns[c][3]}};
                column[c] = {{static_cast<int32_t>(c * kColumn), 0, kColumn, kHeight}, value[c]};
            }
            prefill::apply(command, accum, {column[0], column[1], column[2], column[3]});
            for (const gamevk::Target* target : {&id, &albedo, &position, &accum, &sky})
                target->transition(command, colorLayout, readLayout);
            const VkRenderingAttachmentInfo out =
                pass_common::attachment(scene, colorLayout, VK_ATTACHMENT_LOAD_OP_LOAD);
            VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
            rendering.renderArea.extent = {kWidth, kHeight};
            rendering.layerCount = 1;
            rendering.colorAttachmentCount = 1;
            rendering.pColorAttachments = &out;
            vkCmdBeginRendering(command, &rendering);
            gamevk::setViewport(command, {kWidth, kHeight});
            vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
            vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
            vkCmdDraw(command, 3, 1, 0, 0);
            vkCmdEndRendering(command);
        });
        return offscreen::readback(device, scene, colorLayout);
    };
    const auto draw = [&](bool dropAlpha) {
        Columns columns;
        for (uint32_t c = 0; c < 4; ++c)
            columns[c] = {kAccum[0], kAccum[1], kAccum[2], dropAlpha ? 0.f : kAlpha[c]};
        return render({kAlbedo, kAlbedo, kAlbedo}, columns);
    };

    const auto compare = [&](const std::vector<uint8_t>& got) {
        const float linear = std::pow(kAlbedo, 2.2f);
        uint32_t wrong = 0;
        for (uint32_t y = 0; y < kHeight; ++y)
            for (uint32_t x = 0; x < kWidth; ++x)
            {
                bool bad = false;
                for (uint32_t c = 0; c < 3; ++c)
                {
                    uint16_t half;
                    std::memcpy(&half, &got[(y * kWidth + x) * 8 + c * 2], 2);
                    const float want = std::fmax(kAccum[c] + kAlpha[x / kColumn] * linear, 0.f);
                    bad |= !(std::fabs(pass_common::fromHalf(half) - want) <= tolerance.error);
                }
                wrong += bad;
            }
        return wrong;
    };

    const std::vector<uint8_t> first = draw(false);
    const uint32_t wrong = compare(first);
    const uint32_t dropped = compare(draw(true));
    const bool detected = dropped >= tolerance.control;
    std::printf("resolve_emissive: wrong=%u\n", wrong);
    std::printf("resolve_emissive: control alpha_dropped wrong=%u %s\n", dropped, detected ? "detected" : "MISSED");

    // Clamp order, channel order and partial fog (T03). Not part of the digest.
    // Three channels differ in albedo; a positive ambient term recovers a sum that
    // is negative before it, so a clamp ahead of the hemisphere light shows.
    bool order = false;
    {
        const std::array<float, 3> colour{200.f / 255.f, 128.f / 255.f, 64.f / 255.f},
            swapped{colour[2], colour[1], colour[0]};
        float linear[3];
        for (int i = 0; i < 3; ++i)
            linear[i] = std::pow(colour[i], 2.2f);
        const Columns columns{{{linear[0] - 0.02f, linear[1] - 0.02f, linear[2] - 0.02f, -1.f},
            {0.3f, 0.2f, 0.1f, 2.f}, {0.f, 0.f, 0.f, -2.f}, {0.1f, 0.2f, 0.3f, 0.f}}};
        const Columns zero{}, one{{{1, 1, 1, 0}, {1, 1, 1, 0}, {1, 1, 1, 0}, {1, 1, 1, 0}}};
        const auto setConstants = [&](bool fogged) {
            level_deferred::Constants lit = constants;
            lit.ambient[0] = 0.8f, lit.ambient[1] = 0.7f, lit.ambient[2] = 0.9f;
            lit.fogFar = fogged ? 6.f : 0.f;
            std::memcpy(uniform.mapped, &lit, sizeof(lit));
            uniform.flush();
        };
        const auto at = [](const std::vector<uint8_t>& bytes, size_t i) {
            uint16_t half;
            std::memcpy(&half, &bytes[i / 3 * 8 + i % 3 * 2], 2);
            return pass_common::fromHalf(half);
        };
        setConstants(false);
        const std::vector<uint8_t> hemi = render(colour, zero), clearRef = render(colour, one),
                                   clear = render(colour, columns), mixed = render(swapped, columns);
        setConstants(true);
        const std::vector<uint8_t> fogRef = render(colour, one), fogged = render(colour, columns);
        uint32_t wrongClear = 0, wrongFog = 0, early = 0, swap = 0, noFog = 0;
        float brightest = 0.f;
        for (size_t p = 0; p < size_t{kWidth} * kHeight; ++p)
        {
            const uint32_t column = static_cast<uint32_t>(p % kWidth) / kColumn;
            bool badClear = false, badFog = false, earlyDiffers = false, swapDiffers = false;
            for (uint32_t ch = 0; ch < 3; ++ch)
            {
                const size_t i = p * 3 + ch;
                const float h = at(hemi, i);
                const float term = columns[column][ch] + columns[column][3] * linear[ch];
                const float want = std::fmax(term + h, 0.f);
                const float k = at(fogRef, i) / at(clearRef, i);
                brightest = std::fmax(brightest, h);
                noFog += !(k > 0.f && k < 0.99f);
                badClear |= !(std::fabs(at(clear, i) - want) <= tolerance.error);
                badFog |= !(std::fabs(at(fogged, i) - want * k) <= tolerance.error);
                earlyDiffers |= std::fabs(std::fmax(term, 0.f) + h - want) > tolerance.error;
                swapDiffers |= std::fabs(at(mixed, i) - want) > tolerance.error;
            }
            wrongClear += badClear, wrongFog += badFog, early += earlyDiffers, swap += swapDiffers;
        }
        order = !wrongClear && !wrongFog && !noFog && brightest > 0.01f && early >= tolerance.control &&
            swap >= tolerance.control;
        std::printf("resolve_emissive: clamp order wrong=%u fogged_wrong=%u unfogged_values=%u hemi_max=%.3f "
                    "early_clamp_would_differ=%u control swapped_albedo wrong=%u %s\n",
            wrongClear, wrongFog, noFog, brightest, early, swap, order ? "ok" : "BAD");
    }

    vkDestroyPipeline(vk, pipeline, nullptr);
    vkDestroyDescriptorPool(vk, pool, nullptr);
    vkDestroyPipelineLayout(vk, layout, nullptr);
    vkDestroyDescriptorSetLayout(vk, setLayout, nullptr);
    vkDestroySampler(vk, sampler, nullptr);
    offscreen::write(device, "scene.rgba16f", first.data(), first.size());
    return {wrong <= tolerance.wrong && detected && order, offscreen::hash(first.data(), first.size())};
}
}

HOST_PASS(resolve_emissive, run);
