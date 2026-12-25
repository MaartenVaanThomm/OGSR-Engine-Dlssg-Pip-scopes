// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "display_chain.h"

#include "display.h"
#include "emissive.h"
#include "exposure.h"
#include "phase_pp.h"

#include <array>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>

namespace gamevk
{
namespace
{
constexpr VkImageLayout kWrite = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                        kRead = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
constexpr VkFormat kHalf = VK_FORMAT_R16G16B16A16_SFLOAT, kByte = VK_FORMAT_R8G8B8A8_UNORM;

void clearBlack(VkCommandBuffer command, const Target& target)
{
    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = target.view();
    color.imageLayout = kWrite;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea.extent = target.extent();
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &color;
    vkCmdBeginRendering(command, &rendering);
    vkCmdEndRendering(command);
}
}

struct DisplayChain::State
{
    VkPhysicalDevice physical;
    VkDevice device;
    DisplayPasses passes;
    Exposure exposure;
    Tonemap tonemap;
    PhasePp phasePp;
    std::array<EmissivePass, slots> emissivePasses;
    VkSampler noiseSampler{};
    VkExtent2D extent{};
    uint32_t written = 1; // the scale of the last recording

    struct Images
    {
        Target emissive, toned, shaft0, shaft1, shafted, blurH, blurV, bloom, combined;
        std::array<std::unique_ptr<Target>, 6> down; // tmp2 .. tmp64
        std::array<std::unique_ptr<Target>, 5> up;   // 32, 16, 8, 4, 2
        Images(VkPhysicalDevice p, VkDevice d, VkExtent2D e)
            : emissive(p, d, kByte, e.width, e.height), toned(p, d, kHalf, e.width, e.height),
              shaft0(p, d, kByte, e.width, e.height), shaft1(p, d, kByte, e.width, e.height),
              shafted(p, d, kHalf, e.width, e.height), blurH(p, d, kByte, e.width / 2, e.height / 2),
              blurV(p, d, kByte, e.width / 2, e.height / 2), bloom(p, d, kHalf, e.width / 2, e.height / 2),
              combined(p, d, kHalf, e.width, e.height)
        {
            for (uint32_t i = 0; i < 6; ++i)
                down[i] = std::make_unique<Target>(p, d, kHalf, e.width / (2u << i), e.height / (2u << i));
            for (uint32_t i = 0; i < 5; ++i)
                up[i] = std::make_unique<Target>(p, d, kHalf, e.width / (32u >> i), e.height / (32u >> i));
        }
    };
    std::unique_ptr<Images> images;

    State(VkPhysicalDevice physical, VkDevice device, float mipBias)
        : physical(physical), device(device), passes(physical, device, slots),
          exposure(physical, device, {}, slots), tonemap(physical, device, slots),
          phasePp(physical, device, mipBias, VK_SAMPLER_ADDRESS_MODE_REPEAT, outputFormat, slots),
          emissivePasses{EmissivePass(physical, device, kByte), EmissivePass(physical, device, kByte)},
          noiseSampler(displaySampler(device, VK_SAMPLER_ADDRESS_MODE_REPEAT, mipBias))
    {
    }
    ~State() { vkDestroySampler(device, noiseSampler, nullptr); }
};

DisplayChain::DisplayChain(VkPhysicalDevice physical, VkDevice device, float mipBias)
    : state_(std::make_unique<State>(physical, device, mipBias))
{
}
DisplayChain::~DisplayChain() = default;

void DisplayChain::resize(VkExtent2D extent)
{
    State& s = *state_;
    if (s.images && s.extent.width == extent.width && s.extent.height == extent.height)
        return;
    if (extent.width < 64 || extent.height < 64)
        throw std::runtime_error("display chain: extent below 64");
    s.images.reset();
    s.images = std::make_unique<State::Images>(s.physical, s.device, extent);
    s.extent = extent;
    s.exposure.reset();
}

void DisplayChain::record(VkCommandBuffer command, const DisplayChainFrame& f)
{
    State& s = *state_;
    if (!s.images || f.extent.width != s.extent.width || f.extent.height != s.extent.height)
        throw std::runtime_error("display chain: frame size without resize");
    if (f.slot >= slots || !f.display || !f.view || !f.scene || !f.position || !f.depth || !f.output)
        throw std::runtime_error("display chain: incomplete frame");
    const vk_display::Display& d = *f.display;
    const auto image = [&](uint32_t index) {
        if (index >= f.images.size())
            throw std::runtime_error("display chain: image index");
        return f.images[index];
    };
    const VkImageView blueNoise = image(d.blueNoise), grain = image(d.final.noiseImage);
    const State::Images& m = *s.images;
    const VkExtent2D screen = s.extent;

    DisplaySettings settings{};
    if (d.shafts)
    {
        settings.shaftIntensity = d.shafts->intensity;
        settings.shaftLength = d.shafts->length;
        settings.shaftRadius = d.shafts->radius;
    }
    std::memcpy(settings.bloom, d.bloom, 16);
    std::memcpy(settings.blur, d.blur, 16);
    settings.exposure = d.exposure;
    settings.gamma = d.gamma;
    settings.saturation = d.saturation;
    settings.flareBlend = d.flareBlend;
    std::memcpy(settings.grading, d.grading, 12);
    std::memcpy(settings.sunDirection, d.sunDirection, 12);
    std::memcpy(settings.sunColor, d.sunColor, 12);
    settings.flags = d.flags;
    std::memcpy(settings.viewProjection, f.view->viewProjection, 64);
    std::memcpy(settings.eye, f.view->eye, 12);
    std::memcpy(settings.eyeDirection, f.view->eyeDirection, 12);

    // The slot is idle, so its sets may change.
    s.passes.reset(f.slot);
    s.exposure.bindScene(f.slot, f.scene, screen);
    s.tonemap.bindScene(f.slot, f.scene, s.exposure);
    s.phasePp.prepare(m.combined.sampledView(), grain, f.slot);

    m.emissive.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, kWrite);
    clearBlack(command, m.emissive);
    if (f.emissive)
    {
        m.emissive.transition(command, kWrite, kWrite);
        s.emissivePasses[f.slot].record(command, *f.emissive, m.emissive, f.depth);
    }
    m.emissive.transition(command, kWrite, kRead);

    ExposureInputs exposure{};
    std::memcpy(exposure.middleGray, d.middleGray, 16);
    s.written = s.exposure.current();
    s.exposure.record(command, exposure, f.slot);

    const TonemapInputs tone{d.exposure, d.saturation, {d.grading[0], d.grading[1], d.grading[2]}, d.flags};
    m.toned.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, kWrite);
    s.tonemap.record(command, tone, s.written, m.toned.view(), screen, f.slot);
    m.toned.transition(command, kWrite, kRead);

    const Target* lit = &m.toned;
    if (d.shafts)
    {
        s.passes.shaftMask(command, settings, f.position, screen, m.shaft0);
        s.passes.shaftBlur(command, settings, 1.f, m.shaft0.sampledView(), m.shaft1);
        s.passes.shaftBlur(command, settings, .7f, m.shaft1.sampledView(), m.shaft0);
        s.passes.shaftBlur(command, settings, .3f, m.shaft0.sampledView(), m.shaft1);
        s.passes.shaftFinal(command, settings, m.shaft1.sampledView(), m.toned.sampledView(), m.shafted);
        lit = &m.shafted;
    }
    s.passes.blur(command, screen, lit->sampledView(), m.blurH);
    s.passes.blur(command, screen, m.blurH.sampledView(), m.blurV);
    s.passes.bloomBuild(
        command, settings, m.blurV.sampledView(), m.emissive.sampledView(), f.position, m.bloom);
    for (uint32_t i = 0; i < 6; ++i)
        s.passes.bloomDown(command, settings, screen, 2u << i,
            i ? m.down[i - 1]->sampledView() : m.bloom.sampledView(), *m.down[i]);
    // ogsr_bloom_upsample.s: pass 0 binds tmp64 twice.
    for (uint32_t i = 0; i < 5; ++i)
        s.passes.bloomUp(command, settings, screen, 32u >> i,
            i ? m.up[i - 1]->sampledView() : m.down[5]->sampledView(), m.down[5 - i]->sampledView(), *m.up[i]);
    s.passes.bloomCombine(command, settings, screen, m.up[4]->sampledView(), m.bloom);
    s.passes.combine(
        command, settings, lit->sampledView(), m.bloom.sampledView(), blueNoise, s.noiseSampler, m.combined);
    if (f.afterCombine)
        f.afterCombine(command, m.combined);
    if (d.flare)
    {
        DisplaySprite quad{};
        std::memcpy(quad.corners, d.flare->corners, 64);
        std::memcpy(quad.color, d.flare->color, 16);
        quad.image = image(d.flare->image);
        quad.sampler = f.imageSampler;
        s.passes.sprite(command, settings, quad, f.position, m.combined);
    }

    PhasePpInputs post{};
    post.color = d.final.color;
    post.gray = d.final.gray;
    std::memcpy(post.brightness, d.final.brightness, 12);
    std::memcpy(post.base0, d.final.base0, 16);
    std::memcpy(post.base1, d.final.base1, 16);
    std::memcpy(post.noise, d.final.noise, 16);
    s.phasePp.record(command, post, f.output, screen, f.slot);
}

void DisplayChain::submitted() { state_->exposure.swap(); }

const Target* DisplayChain::image(std::string_view name) const
{
    const State& s = *state_;
    if (name == "bloom256") return &s.exposure.bloom();
    if (name == "lum64") return &s.exposure.luminance64();
    if (name == "lum8") return &s.exposure.luminance8();
    if (!s.images)
        return nullptr;
    const State::Images& m = *s.images;
    const std::pair<std::string_view, const Target*> named[]{{"emissive", &m.emissive}, {"toned", &m.toned},
        {"sunshafts_0", &m.shaft0}, {"sunshafts_1", &m.shaft1}, {"shafted", &m.shafted}, {"blur_h_2", &m.blurH},
        {"blur_2", &m.blurV}, {"ssfx_bloom1", &m.bloom}, {"combined", &m.combined}};
    for (const auto& [key, target] : named)
        if (name == key)
            return target;
    return nullptr;
}

const Target& DisplayChain::scale() const { return state_->exposure.scale(state_->written); }
}
