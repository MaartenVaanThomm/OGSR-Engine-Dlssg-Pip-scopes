// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "display.h"

#include "buffers.h"
#include "level_post_bloom.h"
#include "n7_spv.h"

#include <cstring>
#include <initializer_list>
#include <vector>

namespace gamevk
{
namespace
{
constexpr uint32_t kDraws = 64, kStride = 256;

enum class Program
{
    ShaftMask, ShaftBlur, ShaftFinal, Blur, BloomBuild, BloomDown, BloomUp, BloomCombine, Combine, Sprite
};
struct ProgramInfo
{
    Shader vertex, pixel;
    uint32_t images, samplers;
};
ProgramInfo info(Program p)
{
    using namespace n7_spv;
    const Shader shaftVs{post_shafts_VSMain, "VSMain"}, bloomVs{bloom_build_VSMain, "VSMain"};
    switch (p)
    {
    case Program::ShaftMask: return {shaftVs, {post_shafts_PSMain, "PSMain"}, 1, 0};
    case Program::ShaftBlur: return {shaftVs, {post_shafts_PSBlur, "PSBlur"}, 1, 0};
    case Program::ShaftFinal: return {shaftVs, {post_shafts_PSFinal, "PSFinal"}, 2, 1};
    case Program::Blur: return {{post_blur_VSMain, "VSMain"}, {post_blur_PSMain, "PSMain"}, 1, 1};
    case Program::BloomBuild: return {bloomVs, {bloom_build_PSMain, "PSMain"}, 3, 2};
    case Program::BloomDown: return {bloomVs, {bloom_downsample_PSMain, "PSMain"}, 1, 1};
    case Program::BloomUp: return {bloomVs, {bloom_upsample_PSMain, "PSMain"}, 2, 1};
    case Program::BloomCombine: return {bloomVs, {bloom_combine_PSMain, "PSMain"}, 1, 1};
    case Program::Combine: return {{combine_VSMain, "VSMain"}, {combine_PSMain, "PSMain"}, 3, 2};
    default: return {{flare_VSMain, "VSMain"}, {flare_PSMain, "PSMain"}, 2, 1};
    }
}

struct ShaftConstants
{
    float inputRes[4], eye[4], eyeDirection[4], sunDirection[4], viewProjection[16], params[4], sunColor[4];
};
static_assert(sizeof(ShaftConstants) == 160);
struct BlurConstants
{
    float screenRes[4], params[4];
    uint32_t conversion;
};
static_assert(sizeof(BlurConstants) == 36);
struct BuildConstants
{
    float threshold, sky, skyEpsilon, response, gradeColor[3], gradeExposure, gradeSaturation, responseScale;
};
static_assert(sizeof(BuildConstants) == 40);
struct BloomCombineConstants
{
    float screen[2], exposure, vibrance, gradedBlack[3];
};
static_assert(sizeof(BloomCombineConstants) == 28);
struct CombineConstants
{
    float viewProjection[16], eye[3], flareBlend, sunDirection[3], exposure, sunColor[3], gamma, grading[3],
        saturation, screen[2];
    uint32_t flags;
};
static_assert(sizeof(CombineConstants) == 140);
struct SpriteConstants
{
    float viewProjection[16], corners[4][4], color[4];
};
static_assert(sizeof(SpriteConstants) == 144);

// HLSL mul(M, column) on a row_major matrix needs the row-vector matrix transposed.
void transpose(float (&out)[16], const float (&in)[16])
{
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c)
            out[r * 4 + c] = in[c * 4 + r];
}
}

struct DisplayPasses::State
{
    VkPhysicalDevice physical;
    VkDevice device;
    VkPhysicalDeviceMemoryProperties memory{};
    VkSampler linearClamp{}, linearWrap{}, pointClamp{};
    struct Slot
    {
        VkDescriptorPool pool{};
        MappedBuffer constants;
        uint32_t used = 0;
        explicit Slot(VkDevice device) : constants(device) {}
    };
    std::vector<std::unique_ptr<Slot>> slots;
    Slot* slot = nullptr;
    MappedBuffer indices;
    struct Entry
    {
        Program program;
        VkFormat format;
        VkDescriptorSetLayout setLayout;
        VkPipelineLayout layout;
        VkPipeline pipeline;
    };
    std::vector<Entry> entries;

    State(VkPhysicalDevice physical, VkDevice device)
        : physical(physical), device(device), indices(device)
    {
    }
    ~State()
    {
        for (const Entry& e : entries)
        {
            vkDestroyPipeline(device, e.pipeline, nullptr);
            vkDestroyPipelineLayout(device, e.layout, nullptr);
            vkDestroyDescriptorSetLayout(device, e.setLayout, nullptr);
        }
        for (const VkSampler s : {linearClamp, linearWrap, pointClamp})
            if (s)
                vkDestroySampler(device, s, nullptr);
        for (const auto& each : slots)
            if (each->pool)
                vkDestroyDescriptorPool(device, each->pool, nullptr);
    }

    VkSampler sampler(VkFilter filter, VkSamplerAddressMode address) const
    {
        VkSamplerCreateInfo create{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        create.magFilter = create.minFilter = filter;
        create.addressModeU = create.addressModeV = create.addressModeW = address;
        VkSampler out{};
        require(vkCreateSampler(device, &create, nullptr, &out), "display sampler");
        return out;
    }

    void create(uint32_t count)
    {
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        linearClamp = sampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
        linearWrap = sampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT);
        pointClamp = sampler(VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
        const VkDescriptorPoolSize sizes[3]{{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, kDraws},
            {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kDraws * 3}, {VK_DESCRIPTOR_TYPE_SAMPLER, kDraws * 2}};
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = kDraws;
        poolInfo.poolSizeCount = 3;
        poolInfo.pPoolSizes = sizes;
        for (uint32_t i = 0; i < count; ++i)
        {
            slots.push_back(std::make_unique<Slot>(device));
            require(vkCreateDescriptorPool(device, &poolInfo, nullptr, &slots.back()->pool), "display pool");
            slots.back()->constants.ensure(memory, size_t{kDraws} * kStride, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        }
        slot = slots.at(0).get();
        const uint16_t strip[6]{0, 1, 2, 2, 1, 3};
        indices.ensure(memory, sizeof(strip), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        std::memcpy(indices.mapped, strip, sizeof(strip));
        indices.flush();
    }

    const Entry& entry(Program program, VkFormat format)
    {
        for (const Entry& e : entries)
            if (e.program == program && e.format == format)
                return e;
        const ProgramInfo p = info(program);
        constexpr VkShaderStageFlags stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
        std::vector<VkDescriptorSetLayoutBinding> bindings{{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, stages}};
        for (uint32_t i = 0; i < p.images; ++i)
            bindings.push_back({16 + i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, stages});
        for (uint32_t i = 0; i < p.samplers; ++i)
            bindings.push_back({48 + i, VK_DESCRIPTOR_TYPE_SAMPLER, 1, stages});
        Entry e{program, format};
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount = static_cast<uint32_t>(bindings.size());
        setInfo.pBindings = bindings.data();
        require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &e.setLayout), "display set layout");
        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &e.setLayout;
        require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &e.layout), "display pipeline layout");
        const VkFormat colors[1]{format};
        // D3D srcalpha/one on colour and alpha (effects_sun.s).
        const VkPipelineColorBlendAttachmentState add[1]{{VK_TRUE, VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE,
            VK_BLEND_OP_ADD, VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD, 0xf}};
        PipelineDesc desc;
        desc.vertex = p.vertex;
        desc.pixel = p.pixel;
        desc.layout = e.layout;
        desc.colors = colors;
        if (program == Program::Sprite)
            desc.blend = add;
        e.pipeline = graphicsPipeline(device, desc);
        entries.push_back(e);
        return entries.back();
    }

    void draw(VkCommandBuffer command, Program program, const void* data, size_t bytes,
        std::initializer_list<VkImageView> images, std::initializer_list<VkSampler> samplers, const Target& out)
    {
        if (slot->used == kDraws)
            throw std::runtime_error("display: too many draws without reset");
        const Entry e = entry(program, out.format());
        const VkDeviceSize offset = VkDeviceSize{slot->used++} * kStride;
        std::memcpy(slot->constants.mapped + offset, data, bytes);
        slot->constants.flush();
        VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocate.descriptorPool = slot->pool;
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &e.setLayout;
        VkDescriptorSet set{};
        require(vkAllocateDescriptorSets(device, &allocate, &set), "display set");
        const VkDescriptorBufferInfo buffer{slot->constants.buffer, offset, bytes};
        std::vector<VkDescriptorImageInfo> infos;
        for (const VkImageView view : images)
            infos.push_back({VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
        for (const VkSampler s : samplers)
            infos.push_back({s, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED});
        std::vector<VkWriteDescriptorSet> writes;
        const auto write = [&](uint32_t binding, VkDescriptorType type) -> VkWriteDescriptorSet& {
            VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w.dstSet = set;
            w.dstBinding = binding;
            w.descriptorCount = 1;
            w.descriptorType = type;
            return writes.emplace_back(w);
        };
        write(0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER).pBufferInfo = &buffer;
        const uint32_t imageCount = static_cast<uint32_t>(images.size());
        for (uint32_t i = 0; i < infos.size(); ++i)
        {
            const bool image = i < imageCount;
            write(image ? 16 + i : 48 + i - imageCount,
                image ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLER).pImageInfo = &infos[i];
        }
        vkUpdateDescriptorSets(device, static_cast<uint32_t>(writes.size()), writes.data(), 0, nullptr);

        const bool blend = program == Program::Sprite;
        out.transition(command, blend ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
            VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        color.imageView = out.view();
        color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        // Full-screen draws replace every pixel.
        color.loadOp = blend ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = out.extent();
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachments = &color;
        vkCmdBeginRendering(command, &rendering);
        setViewport(command, out.extent());
        vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, e.pipeline);
        vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, e.layout, 0, 1, &set, 0, nullptr);
        if (blend)
        {
            vkCmdBindIndexBuffer(command, indices.buffer, 0, VK_INDEX_TYPE_UINT16);
            vkCmdDrawIndexed(command, 6, 1, 0, 0, 0);
        }
        else
            vkCmdDraw(command, 3, 1, 0, 0);
        vkCmdEndRendering(command);
        out.transition(command, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }

    ShaftConstants shaftConstants(const DisplaySettings& s, VkExtent2D size, float sampleSize) const
    {
        ShaftConstants c{};
        const float w = static_cast<float>(size.width), h = static_cast<float>(size.height);
        const float res[4]{w, h, 1 / w, 1 / h};
        std::memcpy(c.inputRes, res, 16);
        std::memcpy(c.eye, s.eye, 12);
        std::memcpy(c.eyeDirection, s.eyeDirection, 12);
        std::memcpy(c.sunDirection, s.sunDirection, 12);
        transpose(c.viewProjection, s.viewProjection);
        const float params[4]{s.shaftIntensity, s.shaftLength, sampleSize, s.shaftRadius};
        std::memcpy(c.params, params, 16);
        std::memcpy(c.sunColor, s.sunColor, 12);
        return c;
    }
};

DisplayPasses::DisplayPasses(VkPhysicalDevice physical, VkDevice device, uint32_t slots)
    : state_(std::make_unique<State>(physical, device))
{
    state_->create(slots);
}
DisplayPasses::~DisplayPasses() = default;

void DisplayPasses::reset(uint32_t slot)
{
    state_->slot = state_->slots.at(slot).get();
    require(vkResetDescriptorPool(state_->device, state_->slot->pool, 0), "display pool reset");
    state_->slot->used = 0;
}

void DisplayPasses::shaftMask(VkCommandBuffer command, const DisplaySettings& s, VkImageView position,
    VkExtent2D render, const Target& out)
{
    const ShaftConstants c = state_->shaftConstants(s, render, 0);
    state_->draw(command, Program::ShaftMask, &c, sizeof(c), {position}, {}, out);
}

void DisplayPasses::shaftBlur(VkCommandBuffer command, const DisplaySettings& s, float sampleSize,
    VkImageView source, const Target& out)
{
    const ShaftConstants c = state_->shaftConstants(s, out.extent(), sampleSize);
    state_->draw(command, Program::ShaftBlur, &c, sizeof(c), {source}, {}, out);
}

void DisplayPasses::shaftFinal(VkCommandBuffer command, const DisplaySettings& s, VkImageView shafts,
    VkImageView scene, const Target& out)
{
    const ShaftConstants c = state_->shaftConstants(s, out.extent(), 0);
    state_->draw(command, Program::ShaftFinal, &c, sizeof(c), {shafts, scene}, {state_->linearClamp}, out);
}

void DisplayPasses::blur(VkCommandBuffer command, VkExtent2D screen, VkImageView source, const Target& out)
{
    const float w = static_cast<float>(screen.width), h = static_cast<float>(screen.height);
    // blur_params.zw is the fractional half size; R4 draws a quad of its integer part.
    const BlurConstants c{{w, h, 1 / w, 1 / h}, {0, 0, w * .5f, h * .5f}, 0};
    state_->draw(command, Program::Blur, &c, sizeof(c), {source}, {state_->linearClamp}, out);
}

void DisplayPasses::bloomBuild(VkCommandBuffer command, const DisplaySettings& s, VkImageView blur2,
    VkImageView emissive, VkImageView position, const Target& out)
{
    // responseActive 0: R4 reads Blur2 as it is, already in display space.
    const BuildConstants c{s.bloom[0], s.bloom[3], .001f, 0, {}, 0, 0, 0};
    state_->draw(command, Program::BloomBuild, &c, sizeof(c), {blur2, emissive, position},
        {state_->linearWrap, state_->pointClamp}, out);
}

void DisplayPasses::bloomDown(VkCommandBuffer command, const DisplaySettings& s, VkExtent2D screen,
    uint32_t scale, VkImageView source, const Target& out)
{
    const float c[4]{static_cast<float>(screen.width) / scale, static_cast<float>(screen.height) / scale, 0,
        s.blur[0]};
    state_->draw(command, Program::BloomDown, c, sizeof(c), {source}, {state_->linearClamp}, out);
}

void DisplayPasses::bloomUp(VkCommandBuffer command, const DisplaySettings& s, VkExtent2D screen, uint32_t scale,
    VkImageView bloom, VkImageView down, const Target& out)
{
    const float c[4]{static_cast<float>(screen.width) / scale, static_cast<float>(screen.height) / scale, 0,
        s.blur[0]};
    state_->draw(command, Program::BloomUp, c, sizeof(c), {bloom, down}, {state_->linearClamp}, out);
}

void DisplayPasses::bloomCombine(VkCommandBuffer command, const DisplaySettings& s, VkExtent2D screen,
    VkImageView up2, const Target& out)
{
    level_post_bloom::ColorGrade grade;
    grade.exposure = s.exposure;
    grade.saturation = s.saturation;
    grade.color = {s.grading[0], s.grading[1], s.grading[2]};
    grade.useAces = (s.flags & 1u) != 0;
    const auto black = level_post_bloom::gradeBlack(grade);
    const BloomCombineConstants c{{static_cast<float>(screen.width), static_cast<float>(screen.height)},
        s.bloom[1], s.blur[1], {black[0], black[1], black[2]}};
    state_->draw(command, Program::BloomCombine, &c, sizeof(c), {up2}, {state_->linearClamp}, out);
}

void DisplayPasses::combine(VkCommandBuffer command, const DisplaySettings& s, VkImageView scene,
    VkImageView bloom, VkImageView noise, VkSampler noiseSampler, const Target& out)
{
    CombineConstants c{};
    transpose(c.viewProjection, s.viewProjection);
    std::memcpy(c.eye, s.eye, 12);
    c.flareBlend = s.flareBlend;
    std::memcpy(c.sunDirection, s.sunDirection, 12);
    c.exposure = s.exposure;
    std::memcpy(c.sunColor, s.sunColor, 12);
    c.gamma = s.gamma;
    std::memcpy(c.grading, s.grading, 12);
    c.saturation = s.saturation;
    c.screen[0] = static_cast<float>(out.extent().width);
    c.screen[1] = static_cast<float>(out.extent().height);
    c.flags = s.flags;
    state_->draw(command, Program::Combine, &c, sizeof(c), {scene, bloom, noise},
        {state_->linearClamp, noiseSampler}, out);
}

void DisplayPasses::sprite(VkCommandBuffer command, const DisplaySettings& s, const DisplaySprite& quad,
    VkImageView position, const Target& target)
{
    SpriteConstants c{};
    std::memcpy(c.viewProjection, s.viewProjection, 64);
    std::memcpy(c.corners, quad.corners, 64);
    std::memcpy(c.color, quad.color, 16);
    state_->draw(command, Program::Sprite, &c, sizeof(c), {quad.image, position}, {quad.sampler}, target);
}
}
