// Pass "display_chain": game/display_chain over a run of frames with two slots,
// compared with the CPU chain of display_chain_fixture.h.
//
//   D0  recorded, never submitted (before the history was ever cleared)
//   F0  first frame; every image compared
//   F1  slot 1 and F2 slot 0, both submitted before either is waited for, each
//       with its own scene image
//   D1  recorded, never submitted
//   F3  new scene generation, no shafts, no sun sprite: the history continues
//   F4  resized: the history restarts; every image compared
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "display_chain.h"
#include "display_chain_fixture.h"
#include "display_image.h"
#include "display_pass.h"
#include "emissive.h"
#include "prefill.h"
#include "textures.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>

namespace fx = chain_fixture;

namespace
{
using display::Format;
using display::Image;
using gamevk::require;

constexpr VkImageLayout kWrite = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                        kRead = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                        kDepth = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

enum class Plant
{
    None,
    CommitDropped,     // submitted() after D1
    ResetOnGeneration, // the history restarts before F3
    OneScene           // F2 reads F1's scene image
};

std::map<std::string, float> tolerances()
{
    std::ifstream file(DISPLAY_CHAIN_TOLERANCE);
    std::map<std::string, float> values;
    for (std::string line; std::getline(file, line);)
    {
        std::istringstream in(line);
        std::string key;
        float value = 0;
        if (in >> key && key[0] != '#' && in >> value)
            values[key] = value;
    }
    if (values.size() != 7)
        throw std::runtime_error("display_chain tolerance file is incomplete");
    return values;
}

std::unique_ptr<pass_common::Image> upload(const offscreen::Device& device, const Image& image)
{
    const bool bytes = image.format == Format::unorm8;
    std::vector<uint8_t> data;
    for (const display::F4& t : image.texels)
        for (int c = 0; c < 4; ++c)
            if (bytes)
                data.push_back(uint8_t(std::lround(display::saturate(t[c]) * 255.f)));
            else
            {
                // The values are already halves; toHalf takes zero or a positive normal.
                const uint16_t h = exposure_fixture::toHalf(t[c]);
                data.push_back(uint8_t(h));
                data.push_back(uint8_t(h >> 8));
            }
    return std::make_unique<pass_common::Image>(device,
        bytes ? VK_FORMAT_R8G8B8A8_UNORM : VK_FORMAT_R16G16B16A16_SFLOAT, uint32_t(image.width),
        uint32_t(image.height), data.data(), data.size());
}

Image decode(const std::vector<uint8_t>& data, int w, int h, VkFormat format)
{
    const bool bytes = format != VK_FORMAT_R16G16B16A16_SFLOAT;
    Image out(w, h, Format::full);
    for (size_t i = 0; i < out.texels.size(); ++i)
        for (int c = 0; c < 4; ++c)
            if (bytes)
                out.texels[i][c] = data[i * 4 + c] / 255.f;
            else
            {
                uint16_t half;
                std::memcpy(&half, &data[i * 8 + c * 2], 2);
                out.texels[i][c] = exposure_fixture::fromHalf(half);
            }
    return out;
}

// Command buffers of this pass, so frames can stay unsubmitted or in flight.
struct Commands
{
    const offscreen::Device& device;
    VkCommandPool pool{};
    VkFence fences[2]{};
    VkCommandBuffer buffers[2]{};
    explicit Commands(const offscreen::Device& device) : device(device)
    {
        VkCommandPoolCreateInfo create{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        create.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        create.queueFamilyIndex = device.family;
        require(vkCreateCommandPool(device.device, &create, nullptr, &pool), "chain command pool");
        VkCommandBufferAllocateInfo allocate{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        allocate.commandPool = pool;
        allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate.commandBufferCount = 2;
        require(vkAllocateCommandBuffers(device.device, &allocate, buffers), "chain command buffers");
        const VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        for (VkFence& f : fences)
            require(vkCreateFence(device.device, &fence, nullptr, &f), "chain fence");
    }
    ~Commands()
    {
        vkDeviceWaitIdle(device.device);
        for (const VkFence f : fences)
            vkDestroyFence(device.device, f, nullptr);
        vkDestroyCommandPool(device.device, pool, nullptr);
    }
    Commands(const Commands&) = delete;
    Commands& operator=(const Commands&) = delete;

    VkCommandBuffer begin(uint32_t slot)
    {
        VkCommandBufferBeginInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        require(vkResetCommandBuffer(buffers[slot], 0), "chain command reset");
        require(vkBeginCommandBuffer(buffers[slot], &info), "chain command begin");
        return buffers[slot];
    }
    void submit(uint32_t slot)
    {
        VkSubmitInfo info{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        info.commandBufferCount = 1;
        info.pCommandBuffers = &buffers[slot];
        require(vkQueueSubmit(device.queue, 1, &info, fences[slot]), "chain submit");
    }
    void wait(uint32_t slot)
    {
        require(vkWaitForFences(device.device, 1, &fences[slot], VK_TRUE, ~0ull), "chain wait");
        require(vkResetFences(device.device, 1, &fences[slot]), "chain fence reset");
    }
};

// One frame's images of the caller: scene, position, depth and output.
struct FrameImages
{
    VkExtent2D extent;
    std::unique_ptr<pass_common::Image> scene, position;
    gamevk::Target depth, output;
    FrameImages(const offscreen::Device& device, int w, int h, float level)
        : extent{uint32_t(w), uint32_t(h)}, scene(upload(device, fx::scene(w, h, level))),
          position(upload(device, fx::position(w, h))),
          depth(device.physical, device.device, VK_FORMAT_D32_SFLOAT, w, h),
          output(device.physical, device.device, VK_FORMAT_B8G8R8A8_UNORM, w, h)
    {
    }
};

struct EmissiveDraws // pointers refer into the object: do not copy
{
    struct Vertex // level_shadow_model::Vertex
    {
        float position[3], uv[2];
        uint16_t joints[4];
        float weights[4];
    };
    static_assert(sizeof(Vertex) == 44);
    Vertex vertices[4]{};
    uint16_t indices[6]{0, 1, 2, 0, 2, 3}; // clockwise on screen
    vk_frame::Mesh mesh{};
    vk_frame::EmissiveDraw draw{};
    vk_frame::Emissive emissive{};
    float identity[16]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    EmissiveDraws()
    {
        const float corner[4][2]{{fx::emissiveLeft, fx::emissiveTop}, {fx::emissiveRight, fx::emissiveTop},
            {fx::emissiveRight, fx::emissiveBottom}, {fx::emissiveLeft, fx::emissiveBottom}};
        for (int i = 0; i < 4; ++i)
            vertices[i] = {{corner[i][0], corner[i][1], .5f}, {.5f, .5f}, {}, {1, 0, 0, 0}};
        mesh = {1u, vertices, indices, static_cast<uint32_t>(vk_frame::MeshKind::ShadowModel), sizeof(Vertex), 4, 6,
            0, 0};
        std::memcpy(draw.model.world, identity, 64);
        std::memcpy(draw.model.objectWorld, identity, 64);
        std::memcpy(draw.model.wvp, identity, 64);
        draw.model.indexCount = 6;
        draw.model.vertexCount = 4;
        draw.model.image = vk_frame::unused;
        draw.mode = static_cast<uint32_t>(level_emissive::Mode::Emissive);
        draw.image = 0;
        emissive = {&draw, 1, .2f};
    }
    EmissiveDraws(const EmissiveDraws&) = delete;
};

struct Result
{
    std::vector<Image> outputs; // F0 to F4, RGBA
    std::vector<float> scales;  // F0, F2, F3, F4
    std::vector<std::pair<std::string, Image>> stages[2]; // F0 and F4
    std::vector<uint8_t> raw0; // F0's output as written, BGRA
};

Result run(const offscreen::Device& device, Plant plant)
{
    display::fixture::Inputs in;
    gamevk::Textures emissiveImages(device.physical, device.device, device.queue, device.family, 1, {});
    {
        uint8_t texels[8 * 8 * 4];
        for (int i = 0; i < 8 * 8 * 4; ++i)
            texels[i] = fx::emissiveTexel[i % 4];
        level_texture::Image image;
        image.width = image.height = 8;
        image.format = level_texture::Format::RGBA8;
        image.mips = {{8, 8, texels, 8 * 4, sizeof(texels)}};
        emissiveImages.upload(image);
        emissiveImages.seal();
    }
    const EmissiveDraws draws;
    gamevk::EmissiveInputs emissive;
    emissive.emissive = &draws.emissive;
    emissive.viewProjection = draws.identity;
    emissive.meshes = &draws.mesh;
    emissive.meshCount = 1;
    emissive.frameImages = &emissiveImages;

    const auto gradient = upload(device, in.gradientImage), blueNoise = upload(device, in.noiseImage),
               grain = upload(device, fx::grain());
    const VkImageView images[]{gradient->view(), blueNoise->view(), grain->view()};
    struct Sampler
    {
        VkDevice device;
        VkSampler sampler;
        ~Sampler() { vkDestroySampler(device, sampler, nullptr); }
    } wrap{device.device, gamevk::displaySampler(device.device, VK_SAMPLER_ADDRESS_MODE_REPEAT, 0.f)};

    vk_display::SunShafts shafts{in.shafts.intensity, in.shafts.length, in.shafts.radius};
    vk_display::FlareQuad flare{};
    std::memcpy(flare.corners, in.flare.corners, 64);
    std::memcpy(flare.color, in.flare.color, 16);
    flare.image = 0;
    vk_display::View view{};
    std::memcpy(view.viewProjection, in.camera.viewProjection, 64);
    std::memcpy(view.eye, in.camera.eye, 12);
    std::memcpy(view.eyeDirection, in.camera.eyeDirection, 12);
    const auto settings = [&](int w, int h, bool effects) {
        vk_display::Display d{};
        d.shafts = effects ? &shafts : nullptr;
        d.flare = effects ? &flare : nullptr;
        d.final.color = fx::postColor;
        d.final.gray = fx::postGray;
        std::memcpy(d.final.brightness, fx::postBrightness, 12);
        fx::postBase(w, h, d.final.base0, d.final.base1);
        std::memcpy(d.final.noise, fx::postNoise, 16);
        d.final.noiseImage = 2;
        std::memcpy(d.middleGray, exposure_fixture::kMiddleGray, 16);
        std::memcpy(d.bloom, in.display.bloom, 16);
        std::memcpy(d.blur, in.display.blur, 16);
        d.exposure = exposure_fixture::kExposure;
        d.saturation = exposure_fixture::kSaturation;
        std::memcpy(d.grading, exposure_fixture::kGrading, 12);
        d.gamma = in.display.gamma;
        d.flareBlend = in.display.flareBlend;
        std::memcpy(d.sunDirection, in.display.sunDirection, 12);
        std::memcpy(d.sunColor, in.display.sunColor, 12);
        d.blueNoise = 1;
        d.flags = 3;
        return d;
    };

    constexpr int w = fx::width, h = fx::height, sw = fx::smallWidth, sh = fx::smallHeight;
    FrameImages f0(device, w, h, 1.f), f1(device, w, h, .3f), f2(device, w, h, 1.6f), dropped(device, w, h, .05f),
        f3(device, w, h, .6f), f4(device, sw, sh, 1.2f);
    gamevk::DisplayChain chain(device.physical, device.device, 0.f);
    Commands commands(device); // destroyed first: it waits for the queue
    chain.resize(f0.extent);

    uint32_t generation = 1;
    const auto record = [&](uint32_t slot, const FrameImages& target, bool effects, const VkImageView* scene) {
        const VkCommandBuffer command = commands.begin(slot);
        target.output.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, kWrite);
        target.depth.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, kDepth);
        VkClearValue open{}, hidden{};
        open.depthStencil.depth = 1.f;
        hidden.depthStencil.depth = .25f;
        const int ww = int(target.extent.width);
        prefill::apply(command, target.depth,
            {{{0, 0, target.extent.width, target.extent.height}, open},
                {{0, 0, uint32_t(ww * 5 / 16), target.extent.height}, hidden}});
        target.depth.transition(command, kDepth, kDepth);
        const vk_display::Display d = settings(ww, int(target.extent.height), effects);
        gamevk::DisplayChainFrame frame{slot, target.extent, scene ? *scene : target.scene->view(),
            target.position->view(), target.depth.view(), target.output.view(), &d, &view, images, wrap.sampler,
            &emissive, generation};
        chain.record(command, frame);
        require(vkEndCommandBuffer(command), "chain command end");
    };
    const auto queue = [&](uint32_t slot) {
        commands.submit(slot);
        chain.submitted();
    };

    Result result;
    const auto output = [&](const FrameImages& target) {
        std::vector<uint8_t> bytes = offscreen::readback(device, target.output, kWrite);
        if (result.raw0.empty())
            result.raw0 = bytes;
        vk_display::swapRedBlue(bytes.data(), bytes.size());
        result.outputs.push_back(decode(bytes, int(target.extent.width), int(target.extent.height),
            VK_FORMAT_R8G8B8A8_UNORM));
    };
    const auto scale = [&] {
        const std::vector<uint8_t> bytes = offscreen::readback(device, chain.scale(), kRead);
        float value = 0;
        std::memcpy(&value, bytes.data(), 4);
        result.scales.push_back(value);
    };
    const auto stages = [&](int which) {
        for (const char* name : {"emissive", "toned", "shafted", "blur_h_2", "blur_2", "ssfx_bloom1", "combined"})
        {
            const gamevk::Target& image = *chain.image(name);
            result.stages[which].emplace_back(name,
                decode(offscreen::readback(device, image, kRead), int(image.extent().width),
                    int(image.extent().height), image.format()));
        }
    };

    record(0, f0, true, nullptr); // D0: never submitted
    record(0, f0, true, nullptr);
    queue(0);
    commands.wait(0);
    output(f0);
    scale();
    stages(0);

    const VkImageView first = f1.scene->view();
    record(1, f1, true, nullptr);
    queue(1);
    record(0, f2, true, plant == Plant::OneScene ? &first : nullptr);
    queue(0);
    commands.wait(1);
    commands.wait(0);
    output(f1);
    output(f2);
    scale();

    record(1, dropped, true, nullptr); // D1: never submitted
    if (plant == Plant::CommitDropped)
        chain.submitted();
    generation = 2;
    if (plant == Plant::ResetOnGeneration)
    {
        chain.resize(f4.extent);
        chain.resize(f0.extent);
    }
    record(1, f3, false, nullptr);
    queue(1);
    commands.wait(1);
    output(f3);
    scale();

    chain.resize(f4.extent);
    record(0, f4, true, nullptr);
    queue(0);
    commands.wait(0);
    output(f4);
    scale();
    stages(1);
    return result;
}

struct Expected
{
    std::vector<fx::Frame> frames; // F0 to F4
    float keptScale;               // F4's scale had the resize kept the history
};

Expected expected()
{
    Expected e;
    fx::History history;
    const auto step = [&](float level, bool effects) {
        e.frames.push_back(fx::frame(history, fx::width, fx::height, level, effects));
        history.current ^= 1;
    };
    step(1.f, true);
    step(.3f, true);
    step(1.6f, true);
    step(.6f, false);
    fx::History kept = history, fresh;
    e.keptScale = fx::frame(kept, fx::smallWidth, fx::smallHeight, 1.2f, true).scale;
    e.frames.push_back(fx::frame(fresh, fx::smallWidth, fx::smallHeight, 1.2f, true));
    return e;
}

offscreen::Outcome chainPass(const offscreen::Device& device)
{
    std::map<std::string, float> t = tolerances();
    const Expected want = expected();
    offscreen::Outcome outcome{true, offscreen::hash(nullptr, 0)};

    const auto wrong = [&](const Image& expect, const Image& got, bool bytes) {
        return fx::differing(expect, got, bytes ? (t["byte_codes"] + .25f) / 255.f : t["half_absolute"],
            bytes ? 0.f : t["half_relative"]);
    };
    const auto score = [&](const std::string& name, const Image& expect, const Image& got, bool bytes) {
        const size_t n = wrong(expect, got, bytes);
        const bool ok = n <= expect.texels.size() * t["max_bad_fraction"];
        float largest = 0; // report only: codes for 8-bit images, value for RGBA16F
        for (size_t i = 0; i < expect.texels.size(); ++i)
            for (int c = 0; c < 4; ++c)
                largest = std::max(largest, std::fabs(got.texels[i][c] - expect.texels[i][c]));
        std::printf("display_chain: %s wrong=%zu of %zu largest_error=%.5f%s %s\n", name.c_str(), n,
            expect.texels.size(), bytes ? largest * 255.f : largest, bytes ? " codes" : "", ok ? "ok" : "BAD");
        outcome.passed &= ok;
    };
    const auto matches = [&](float got, float expect) {
        return std::fabs(got - expect) <= t["scale_relative"] * expect;
    };
    const auto differs = [&](float got, float expect) {
        return std::fabs(got - expect) >= t["control_ratio"] * t["scale_relative"] * expect;
    };
    const auto control = [&](const char* name, bool seen) {
        std::printf("display_chain: control %s %s\n", name, seen ? "detected" : "MISSED");
        outcome.passed &= seen;
    };

    const Result got = run(device, Plant::None);
    const char* frameNames[]{"F0", "F1", "F2", "F3", "F4"};
    for (int which = 0; which < 2; ++which)
    {
        const fx::Frame& f = want.frames[which ? 4 : 0];
        const Image* stage[]{&f.emissive, &f.toned, &f.shafted, &f.blurH, &f.blurV, &f.bloom, &f.combined};
        for (size_t i = 0; i < got.stages[which].size(); ++i)
        {
            const auto& [name, image] = got.stages[which][i];
            score(std::string(which ? "F4 " : "F0 ") + name, *stage[i], image,
                name == "emissive" || name == "blur_h_2" || name == "blur_2");
        }
    }
    for (int i = 0; i < 5; ++i)
    {
        score(std::string(frameNames[i]) + " output", want.frames[i].output, got.outputs[i], true);
        for (const display::F4& texel : got.outputs[i].texels)
            outcome.digest = offscreen::hash(&texel, sizeof(texel), outcome.digest);
        offscreen::write(device, std::string(frameNames[i]) + ".rgba32f", got.outputs[i].texels.data(),
            got.outputs[i].texels.size() * sizeof(display::F4));
    }
    const int scored[]{0, 2, 3, 4};
    for (int i = 0; i < 4; ++i)
    {
        const float expect = want.frames[scored[i]].scale;
        const bool ok = matches(got.scales[i], expect);
        std::printf("display_chain: %s scale=%.5f expected=%.5f %s\n", frameNames[scored[i]], got.scales[i], expect,
            ok ? "ok" : "BAD");
        outcome.passed &= ok;
    }
    outcome.digest = offscreen::hash(got.scales.data(), got.scales.size() * 4, outcome.digest);

    control("history_kept_on_resize", differs(got.scales[3], want.keptScale));
    // The output read as written, without the swap to RGBA.
    control("channel_swap",
        wrong(want.frames[0].output, decode(got.raw0, fx::width, fx::height, VK_FORMAT_R8G8B8A8_UNORM), true) >=
            t["min_control_pixels"]);
    control("dropped_frame_committed", differs(run(device, Plant::CommitDropped).scales[2], want.frames[3].scale));
    control("reset_on_generation", differs(run(device, Plant::ResetOnGeneration).scales[2], want.frames[3].scale));
    control("one_scene_for_both_slots",
        wrong(want.frames[2].output, run(device, Plant::OneScene).outputs[2], true) >= t["min_control_pixels"]);
    return outcome;
}
}

HOST_PASS(display_chain, chainPass);
