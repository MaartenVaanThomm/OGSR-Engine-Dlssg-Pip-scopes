// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), worker D.
#include "exposure.h"

#include "n7_spv.h"

#include <array>

namespace gamevk
{
namespace
{
constexpr VkImageLayout kWrite = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                        kRead = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
}

struct Exposure::State
{
    State(VkPhysicalDevice physical, VkDevice device, const ExposureFaults& faults, uint32_t slots)
        : device(device), faults(faults), slots(slots),
          bloomImage(physical, device, faults.wideBloom ? VK_FORMAT_R16G16B16A16_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM,
              256, 256),
          lum64(physical, device, VK_FORMAT_R16G16B16A16_SFLOAT, 64, 64),
          lum8(physical, device, VK_FORMAT_R16G16B16A16_SFLOAT, 8, 8),
          scales{Target(physical, device, VK_FORMAT_R32_SFLOAT, 1, 1),
              Target(physical, device, VK_FORMAT_R32_SFLOAT, 1, 1)},
          build(physical, device, {n7_spv::lum_build_VSMain, "VSMain"}, {n7_spv::lum_build_PSMain, "PSMain"},
              bloomImage.format(), 2, 1, 8, 2 * slots),
          first(physical, device, {n7_spv::lum_first_VSMain, "VSMain"}, {n7_spv::lum_first_PSMain, "PSMain"},
              VK_FORMAT_R16G16B16A16_SFLOAT, 1, 1, 0),
          filter(physical, device, {n7_spv::lum_filter_VSMain, "VSMain"}, {n7_spv::lum_filter_PSMain, "PSMain"},
              VK_FORMAT_R16G16B16A16_SFLOAT, 1, 1, 0),
          adapt(physical, device, {n7_spv::lum_adapt_VSMain, "VSMain"}, {n7_spv::lum_adapt_PSMain, "PSMain"},
              VK_FORMAT_R32_SFLOAT, 2, 1, 16, 2)
    {
    }
    ~State()
    {
        if (sampler)
            vkDestroySampler(device, sampler, nullptr);
    }

    VkDevice device;
    ExposureFaults faults;
    uint32_t slots;
    Target bloomImage, lum64, lum8;
    std::array<Target, 2> scales;
    DisplayPass build, first, filter, adapt;
    VkSampler sampler{};
    VkExtent2D extent{};
    bool cleared = false;
};

Exposure::Exposure(VkPhysicalDevice physical, VkDevice device, const ExposureFaults& faults, uint32_t slots)
    : state_(std::make_unique<State>(physical, device, faults, slots))
{
    State& s = *state_;
    s.sampler = displaySampler(device, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 0.f);
    const VkSampler samplers[]{s.sampler};
    // The sets without the scene name only this object's images.
    for (uint32_t i = 0; i < 2; ++i)
    {
        const VkImageView adapt[]{s.lum8.sampledView(), s.scales[i ^ 1].sampledView()};
        s.adapt.bind(i, adapt, samplers);
    }
    const VkImageView first[]{s.bloomImage.sampledView()};
    s.first.bind(0, first, samplers);
    const VkImageView filter[]{s.lum64.sampledView()};
    s.filter.bind(0, filter, samplers);
}

Exposure::~Exposure() = default;

const Target& Exposure::scale(uint32_t index) const { return state_->scales.at(index); }
const Target& Exposure::bloom() const { return state_->bloomImage; }
const Target& Exposure::luminance64() const { return state_->lum64; }
const Target& Exposure::luminance8() const { return state_->lum8; }

void Exposure::prepare(VkImageView scene, VkExtent2D extent)
{
    for (uint32_t slot = 0; slot < state_->slots; ++slot)
        bindScene(slot, scene, extent);
}

void Exposure::bindScene(uint32_t slot, VkImageView scene, VkExtent2D extent)
{
    State& s = *state_;
    s.extent = extent;
    const VkSampler samplers[]{s.sampler};
    // Set slot * 2 + i serves the frames of the slot that write scales[i].
    for (uint32_t i = 0; i < 2; ++i)
    {
        const VkImageView build[]{scene, s.scales[s.faults.staleBloomScale ? i ^ 1 : i].sampledView()};
        s.build.bind(slot * 2 + i, build, samplers);
    }
}

void Exposure::swap()
{
    state_->cleared = true;
    current_ ^= 1;
}

void Exposure::reset()
{
    state_->cleared = false;
    current_ = 1;
}

void Exposure::record(VkCommandBuffer command, const ExposureInputs& inputs, uint32_t slot)
{
    State& s = *state_;
    if (!s.cleared)
    {
        // R4 clears the pool once, ClearRT(0x7f7f7f7f): 127/255. The other
        // images start black, so the planted wrong order reads defined texels.
        const auto clear = [&](const Target& target, float value) {
            target.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, kWrite);
            VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            color.imageView = target.view();
            color.imageLayout = kWrite;
            color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            color.clearValue.color = {{value, value, value, value}};
            VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
            rendering.renderArea.extent = target.extent();
            rendering.layerCount = 1;
            rendering.colorAttachmentCount = 1;
            rendering.pColorAttachments = &color;
            vkCmdBeginRendering(command, &rendering);
            vkCmdEndRendering(command);
            target.transition(command, kWrite, kRead);
        };
        for (const Target& scale : s.scales)
            clear(scale, 127.f / 255.f);
        for (const Target* target : {&s.lum64, &s.lum8, &s.bloomImage})
            clear(*target, 0.f);
    }
    const auto draw = [&](const DisplayPass& pass, uint32_t set, const Target& target, const void* constants) {
        target.transition(command, kRead, kWrite);
        pass.record(command, set, target.view(), target.extent(), constants);
        target.transition(command, kWrite, kRead);
    };
    const float render[2]{static_cast<float>(s.extent.width), static_cast<float>(s.extent.height)};
    draw(s.build, slot * 2 + current_, s.bloomImage, render);
    if (s.faults.wrongOrder)
        draw(s.filter, 0, s.lum8, nullptr);
    draw(s.first, 0, s.lum64, nullptr);
    if (!s.faults.wrongOrder)
        draw(s.filter, 0, s.lum8, nullptr);
    draw(s.adapt, current_, s.scales[current_], inputs.middleGray);
}

Tonemap::Tonemap(VkPhysicalDevice physical, VkDevice device, uint32_t slots)
    : slots_(slots), pass_(physical, device, {n7_spv::tonemap_VSMain, "VSMain"}, {n7_spv::tonemap_PSMain, "PSMain"},
          VK_FORMAT_R16G16B16A16_SFLOAT, 2, 0, 24, 2 * slots)
{
}

void Tonemap::prepare(VkImageView scene, const Exposure& exposure)
{
    for (uint32_t slot = 0; slot < slots_; ++slot)
        bindScene(slot, scene, exposure);
}

void Tonemap::bindScene(uint32_t slot, VkImageView scene, const Exposure& exposure)
{
    for (uint32_t i = 0; i < 2; ++i)
    {
        const VkImageView images[]{scene, exposure.scale(i).sampledView()};
        pass_.bind(slot * 2 + i, images, {});
    }
}

void Tonemap::record(VkCommandBuffer command, const TonemapInputs& inputs, uint32_t scaleIndex, VkImageView output,
    VkExtent2D extent, uint32_t slot) const
{
    // TonemapConstants: float3 grading, exposure, saturation, aces.
    struct
    {
        float grading[3];
        float exposure, saturation;
        uint32_t aces;
    } constants{{inputs.grading[0], inputs.grading[1], inputs.grading[2]}, inputs.exposure, inputs.saturation,
        inputs.flags & 1u};
    static_assert(sizeof(constants) == 24);
    pass_.record(command, slot * 2 + scaleIndex, output, extent, &constants);
}
}
