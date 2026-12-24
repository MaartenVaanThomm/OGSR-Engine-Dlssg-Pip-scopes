// Passes display_blur, display_bloom, display_combine, display_shafts and
// display_sprite: game/display draws each R4 step over the CPU expectation of
// the step before it, and the target is compared with the CPU expectation of
// display_expect.h. Each planted fault must be detected against the unchanged
// expectation.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "buffers.h"
#include "display.h"
#include "display_fixture.h"
#include "raster_fixture.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>

namespace
{
using display::F4;
using display::Format;
using display::Image;
using gamevk::require;
using Target = gamevk::Target;

constexpr VkFormat kHalf = VK_FORMAT_R16G16B16A16_SFLOAT, kByte = VK_FORMAT_R8G8B8A8_UNORM;
constexpr int kWidth = display::fixture::width, kHeight = display::fixture::height;
constexpr VkExtent2D kScreen{kWidth, kHeight};

struct Tolerance
{
    float boundary, halfAbsolute, halfRelative, edge, maxUnscored, minControl;
};
Tolerance loadTolerance()
{
    std::ifstream file(DISPLAY_TOLERANCE);
    std::map<std::string, float> values;
    for (std::string line; std::getline(file, line);)
    {
        std::istringstream in(line);
        std::string key;
        float value = 0;
        if (in >> key && key[0] != '#' && in >> value)
            values[key] = value;
    }
    const auto get = [&](const char* key) {
        const auto found = values.find(key);
        if (found == values.end())
            throw std::runtime_error(std::string("tolerance file lacks ") + key);
        return found->second;
    };
    return {get("unorm_boundary_lsb"), get("half_absolute"), get("half_relative"), get("edge_px"),
        get("max_unscored_fraction"), get("min_control_pixels")};
}

uint16_t toHalf(float v) // v is already a half value
{
    const uint16_t sign = v < 0 ? 0x8000 : 0;
    v = std::fabs(v);
    if (v == 0)
        return sign;
    int exponent = 0;
    const float mantissa = std::frexp(v, &exponent);
    if (exponent < -13)
        return uint16_t(sign | uint16_t(std::lround(std::ldexp(v, 24))));
    return uint16_t(sign | (((exponent + 14) << 10) + (std::lround(std::ldexp(mantissa, 11)) - 1024)));
}

// A sampled image holding a CPU image, RGBA8 for unorm8 images and FP16 otherwise.
class Source
{
public:
    Source(const offscreen::Device& device, const Image& image) : device_(device.device)
    {
        const bool bytes = image.format == Format::unorm8;
        std::vector<uint8_t> data;
        data.reserve(image.texels.size() * 8);
        for (const F4& t : image.texels)
            for (int c = 0; c < 4; ++c)
                if (bytes)
                    data.push_back(uint8_t(std::lround(display::saturate(t[c]) * 255.f)));
                else
                {
                    const uint16_t h = toHalf(t[c]);
                    data.push_back(uint8_t(h));
                    data.push_back(uint8_t(h >> 8));
                }
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = bytes ? kByte : kHalf;
        info.extent = {uint32_t(image.width), uint32_t(image.height), 1};
        info.mipLevels = info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        require(vkCreateImage(device_, &info, nullptr, &image_), "source image");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device_, image_, &requirements);
        VkMemoryAllocateInfo allocate{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocate.allocationSize = requirements.size;
        allocate.memoryTypeIndex = gamevk::memoryType(
            device.memory, requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        require(vkAllocateMemory(device_, &allocate, nullptr, &memory_), "source memory");
        require(vkBindImageMemory(device_, image_, memory_, 0), "source bind");
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = image_;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = info.format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        require(vkCreateImageView(device_, &view, nullptr, &view_), "source view");

        gamevk::MappedBuffer staging(device_);
        staging.ensure(device.memory, data.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        std::memcpy(staging.mapped, data.data(), data.size());
        staging.flush();
        device.submit([&](VkCommandBuffer command) {
            const auto barrier = [&](VkImageLayout from, VkImageLayout to) {
                VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
                b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
                b.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
                b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
                b.oldLayout = from;
                b.newLayout = to;
                b.image = image_;
                b.subresourceRange = view.subresourceRange;
                VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
                dependency.imageMemoryBarrierCount = 1;
                dependency.pImageMemoryBarriers = &b;
                vkCmdPipelineBarrier2(command, &dependency);
            };
            barrier(VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkBufferImageCopy copy{};
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            copy.imageExtent = info.extent;
            vkCmdCopyBufferToImage(
                command, staging.buffer, image_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            barrier(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        });
    }
    ~Source()
    {
        vkDestroyImageView(device_, view_, nullptr);
        vkDestroyImage(device_, image_, nullptr);
        vkFreeMemory(device_, memory_, nullptr);
    }
    Source(const Source&) = delete;
    Source& operator=(const Source&) = delete;
    operator VkImageView() const { return view_; }

private:
    VkDevice device_;
    VkImage image_{};
    VkDeviceMemory memory_{};
    VkImageView view_{};
};

// What a target must hold. exact is the unquantised value of a unorm8 step.
struct Expected
{
    Image value, exact;
    std::vector<uint8_t> skip; // pixels not scored (quad outline)
    // Pixels set in either must equal, in all four channels and within the FP16
    // tolerance, one of the two candidates. A narrower target leaves them out.
    std::vector<uint8_t> either;
    Image first, second;
};
template <class Shader>
Expected bytes(int w, int h, Shader&& shader)
{
    return {display::fullscreen(w, h, Format::unorm8, shader), display::fullscreen(w, h, Format::full, shader), {}};
}

struct Harness
{
    const offscreen::Device& device;
    const char* pass;
    Tolerance tolerance = loadTolerance();
    gamevk::DisplayPasses passes{device.physical, device.device};
    bool passed = true;
    uint64_t digest = 14695981039346656037ULL;

    Target target(int w, int h, VkFormat format) const
    {
        return Target(device.physical, device.device, format, uint32_t(w), uint32_t(h));
    }
    void submit(const std::function<void(VkCommandBuffer)>& record)
    {
        passes.reset();
        device.submit(record);
    }
    std::vector<uint8_t> read(const Target& t) const
    {
        return offscreen::readback(device, t, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }

    struct Count
    {
        size_t wrong = 0, unscored = 0, compared = 0;
        size_t onlyFirst = 0, onlySecond = 0, both = 0; // either pixels
    };
    Count compare(const Target& t, const std::vector<uint8_t>& data, const Expected& want) const
    {
        Count count;
        const bool byteStep = want.value.format == Format::unorm8;
        for (size_t i = 0; i < want.value.texels.size(); ++i)
        {
            if (!want.skip.empty() && want.skip[i])
                continue;
            if (!want.either.empty() && want.either[i])
            {
                if (byteStep)
                    continue;
                bool a = true, b = true;
                for (int channel = 0; channel < 4; ++channel)
                {
                    uint16_t h;
                    std::memcpy(&h, &data[i * 8 + channel * 2], 2);
                    const float got = raster_fixture::halfToFloat(h);
                    const auto matches = [&](float e) {
                        return std::fabs(got - e) <= tolerance.halfAbsolute + tolerance.halfRelative * std::fabs(e);
                    };
                    a &= matches(want.first.texels[i][channel]);
                    b &= matches(want.second.texels[i][channel]);
                }
                count.both += a && b;
                count.onlyFirst += a && !b;
                count.onlySecond += b && !a;
                count.wrong += !a && !b;
                continue;
            }
            bool wrong = false;
            for (int c = 0; c < 4; ++c)
            {
                float got = 0;
                if (t.format() == kByte)
                    got = data[i * 4 + c] / 255.f;
                else
                {
                    uint16_t h;
                    std::memcpy(&h, &data[i * 8 + c * 2], 2);
                    got = raster_fixture::halfToFloat(h);
                }
                const float expected = want.value.texels[i][c];
                ++count.compared;
                if (byteStep)
                {
                    const float raw = display::saturate(want.exact.texels[i][c]) * 255.f;
                    const float off = std::fabs(got * 255.f - expected * 255.f);
                    if (std::fabs(raw - std::floor(raw) - .5f) < tolerance.boundary)
                    {
                        ++count.unscored;
                        wrong |= !(off <= 1.01f);
                    }
                    else
                        wrong |= !(off <= .25f);
                }
                else
                    wrong |= !(std::fabs(got - expected) <=
                        tolerance.halfAbsolute + tolerance.halfRelative * std::fabs(expected));
            }
            count.wrong += wrong;
        }
        return count;
    }
    void nominal(const char* name, const Target& t, const Expected& want)
    {
        const std::vector<uint8_t> data = read(t);
        const Count n = compare(t, data, want);
        std::printf("%s: %s wrong=%zu unscored_values=%zu of %zu\n", pass, name, n.wrong, n.unscored, n.compared);
        passed &= !n.wrong && n.unscored <= n.compared * tolerance.maxUnscored;
        if (!want.either.empty())
            std::printf("%s: %s tie pixels sky_only=%zu no_sky_only=%zu both=%zu\n", pass, name, n.onlyFirst,
                n.onlySecond, n.both);
        digest = offscreen::hash(data.data(), data.size(), digest);
        offscreen::write(device, std::string(name) + ".raw", data.data(), data.size());
    }
    void control(const char* name, const Target& t, const Expected& want)
    {
        const Count n = compare(t, read(t), want);
        const bool detected = n.wrong >= tolerance.minControl;
        std::printf("%s: control %s wrong=%zu %s\n", pass, name, n.wrong, detected ? "detected" : "MISSED");
        passed &= detected;
    }
    // A narrower target than R4's FP16: scored byte-exact against the FP16 expectation.
    void narrow(const char* name, const Target& t, const Expected& want)
    {
        Expected strict = want;
        strict.value.format = Format::unorm8;
        strict.exact = want.value;
        control(name, t, strict);
    }
    offscreen::Outcome outcome() const { return {passed, digest}; }
};

gamevk::DisplaySettings settings(const display::fixture::Inputs& in)
{
    const display::Display& d = in.display;
    gamevk::DisplaySettings s{};
    s.shaftIntensity = d.shafts->intensity;
    s.shaftLength = d.shafts->length;
    s.shaftRadius = d.shafts->radius;
    std::memcpy(s.bloom, d.bloom, 16);
    std::memcpy(s.blur, d.blur, 16);
    s.exposure = d.exposure;
    s.gamma = d.gamma;
    s.saturation = d.saturation;
    s.flareBlend = d.flareBlend;
    std::memcpy(s.grading, d.grading, 12);
    std::memcpy(s.sunDirection, d.sunDirection, 12);
    std::memcpy(s.sunColor, d.sunColor, 12);
    s.flags = d.flags;
    std::memcpy(s.viewProjection, in.camera.viewProjection, 64);
    std::memcpy(s.eye, in.camera.eye, 12);
    std::memcpy(s.eyeDirection, in.camera.eyeDirection, 12);
    return s;
}

offscreen::Outcome shafts(const offscreen::Device& device)
{
    using namespace display;
    Harness h{device, "display_shafts"};
    const fixture::Inputs in;
    const gamevk::DisplaySettings s = settings(in);
    const Source scene(device, in.sceneImage), position(device, in.positionImage);
    const Shafts want = display::shafts(in.sceneImage, in.positionImage, in.display, in.camera);
    const Image* inputs[3] = {&want.mask, &want.pass1, &want.pass2};
    const float sizes[3] = {1.f, .7f, .3f};

    const Target mask = h.target(kWidth, kHeight, kByte);
    h.submit([&](VkCommandBuffer c) { h.passes.shaftMask(c, s, position, kScreen, mask); });
    h.nominal("mask", mask, bytes(kWidth, kHeight,
        [&](float u, float v, int, int) { return shaftMask(in.positionImage, u, v); }));

    for (int i = 0; i < 3; ++i)
    {
        const Source source(device, *inputs[i]);
        const Target out = h.target(kWidth, kHeight, kByte);
        h.submit([&](VkCommandBuffer c) { h.passes.shaftBlur(c, s, sizes[i], source, out); });
        const Expected e = bytes(kWidth, kHeight, [&](float u, float v, int, int) {
            return shaftBlur(*inputs[i], in.display, in.camera, sizes[i], u, v);
        });
        const std::string name = "pass" + std::to_string(i + 1);
        h.nominal(name.c_str(), out, e);
    }
    const Source last(device, want.pass3);
    const Target combined = h.target(kWidth, kHeight, kHalf);
    const Expected lit{want.combined, {}, {}};
    h.submit([&](VkCommandBuffer c) { h.passes.shaftFinal(c, s, last, scene, combined); });
    h.nominal("combined", combined, lit);

    // No wider-target fault: post_shafts PSMain and PSBlur round to UNORM8 in
    // the shader, so an FP16 mask or blur target holds the same values.
    gamevk::DisplaySettings weak = s;
    weak.shaftIntensity /= 3.3f;
    h.submit([&](VkCommandBuffer c) { h.passes.shaftFinal(c, weak, last, scene, combined); });
    h.control("no_factor", combined, lit);
    const Target small = h.target(kWidth, kHeight, kByte);
    h.submit([&](VkCommandBuffer c) { h.passes.shaftFinal(c, s, last, scene, small); });
    h.narrow("rgba8_combined", small, lit);
    return h.outcome();
}

offscreen::Outcome blur(const offscreen::Device& device)
{
    using namespace display;
    Harness h{device, "display_blur"};
    const fixture::Inputs in;
    const Shafts before = display::shafts(in.sceneImage, in.positionImage, in.display, in.camera);
    const Blur want = display::blur(before.combined);
    constexpr int w = kWidth / 2, hh = kHeight / 2;
    const auto step = [&](const Image& source) {
        return bytes(w, hh, [&](float u, float v, int, int) { return spiralBlur(source, kWidth, kHeight, u, v); });
    };
    const Source scene(device, before.combined), unshafted(device, in.sceneImage),
        first(device, want.horizontal);
    const Target horizontal = h.target(w, hh, kByte), vertical = h.target(w, hh, kByte);
    const Expected eh = step(before.combined), ev = step(want.horizontal);
    h.submit([&](VkCommandBuffer c) {
        h.passes.blur(c, kScreen, scene, horizontal);
        h.passes.blur(c, kScreen, first, vertical);
    });
    h.nominal("blur_h_2", horizontal, eh);
    h.nominal("blur_2", vertical, ev);
    h.control("one_step", horizontal, ev);
    h.submit([&](VkCommandBuffer c) {
        h.passes.blur(c, kScreen, unshafted, horizontal);
        h.passes.blur(c, kScreen, horizontal.sampledView(), vertical);
    });
    h.control("before_shafts", vertical, ev);
    const Target wideH = h.target(w, hh, kHalf), wideV = h.target(w, hh, kHalf);
    h.submit([&](VkCommandBuffer c) {
        h.passes.blur(c, kScreen, scene, wideH);
        h.passes.blur(c, kScreen, wideH.sampledView(), wideV);
    });
    h.control("wider_target", wideV, ev);
    return h.outcome();
}

// Black, then the fixture's emissive squares with a value above 1 in the first
// channel: the target's own format decides what is kept.
void drawEmissive(VkCommandBuffer command, const Target& target)
{
    target.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = target.view();
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea.extent = target.extent();
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &color;
    vkCmdBeginRendering(command, &rendering);
    const VkClearAttachment clear{VK_IMAGE_ASPECT_COLOR_BIT, 0, {{{1.5f, .75f, .25f, 1.f}}}};
    for (int y = 8; y < kHeight; y += 32) // (x / 8) % 5 == 2 && (y / 8) % 4 == 1
        for (int x = 16; x < kWidth; x += 40)
        {
            const VkClearRect rect{{{x, y}, {8, std::min(8u, uint32_t(kHeight - y))}}, 0, 1};
            vkCmdClearAttachments(command, 1, &clear, 1, &rect);
        }
    vkCmdEndRendering(command);
    target.transition(command, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

offscreen::Outcome bloom(const offscreen::Device& device)
{
    using namespace display;
    Harness h{device, "display_bloom"};
    const fixture::Inputs in;
    const gamevk::DisplaySettings s = settings(in);
    const fixture::Chain chain = fixture::run(in);
    const Bloom& want = chain.bloomImages;
    const Source blur2(device, chain.blurImages.vertical), blurH(device, chain.blurImages.horizontal),
        position(device, in.positionImage),
        black(device, Image(kWidth, kHeight, Format::unorm8));
    const auto half = [&](const Image& image) { return Expected{image, {}, {}}; };
    const Target emissiveTarget = h.target(kWidth, kHeight, kByte), wideTarget = h.target(kWidth, kHeight, kHalf);
    h.submit([&](VkCommandBuffer c) {
        drawEmissive(c, emissiveTarget);
        drawEmissive(c, wideTarget);
    });
    const VkImageView emissive = emissiveTarget.sampledView();
    h.nominal("emissive", emissiveTarget, {in.emissiveImage, in.emissiveImage, {}});

    const Target build = h.target(kWidth / 2, kHeight / 2, kHalf);
    h.submit([&](VkCommandBuffer c) { h.passes.bloomBuild(c, s, blur2, emissive, position, build); });
    // A half-size pixel centre is the corner of four full-size depth texels, so
    // which one the point sample reads is not defined. Where those four disagree
    // on sky, the pixel must hold the value with the sky factor or the one without.
    Expected wantBuild = half(want.build);
    wantBuild.either.assign(want.build.texels.size(), 0);
    size_t ties = 0;
    for (int y = 0; y < kHeight / 2; ++y)
        for (int x = 0; x < kWidth / 2; ++x)
        {
            int sky = 0;
            for (int k = 0; k < 4; ++k)
                sky += in.positionImage.at(2 * x + (k & 1), 2 * y + (k >> 1)).z <= .001f;
            ties += wantBuild.either[size_t(y) * (kWidth / 2) + x] = sky != 0 && sky != 4;
        }
    const auto uniformDepth = [&](float z) {
        Image depth(kWidth, kHeight, Format::half);
        for (F4& t : depth.texels)
            t.z = z;
        return display::fullscreen(kWidth / 2, kHeight / 2, Format::half, [&](float u, float v, int, int) {
            return bloomBuild(chain.blurImages.vertical, in.emissiveImage, depth, in.display, u, v);
        });
    };
    wantBuild.first = uniformDepth(0);    // sky
    wantBuild.second = uniformDepth(9);   // geometry
    std::printf("display_bloom: build tie pixels=%zu\n", ties);
    h.nominal("build", build, wantBuild);

    const Image* source = &want.build;
    for (int i = 0; i < 6; ++i)
    {
        const uint32_t scale = 2u << i;
        const Source from(device, *source);
        const Target out = h.target(kWidth / scale, kHeight / scale, kHalf);
        h.submit([&](VkCommandBuffer c) { h.passes.bloomDown(c, s, kScreen, scale, from, out); });
        h.nominal(("down" + std::to_string(scale)).c_str(), out, half(want.down[i]));
        source = &want.down[i];
    }
    const Image* small = &want.down[5];
    for (int i = 0; i < 5; ++i)
    {
        const uint32_t scale = 32u >> i;
        const Source from(device, *small), detail(device, i == 0 ? want.down[5] : want.down[5 - i]);
        const Target out = h.target(kWidth / scale, kHeight / scale, kHalf);
        h.submit([&](VkCommandBuffer c) { h.passes.bloomUp(c, s, kScreen, scale, from, detail, out); });
        h.nominal(("up" + std::to_string(scale)).c_str(), out, half(want.up[i]));
        small = &want.up[i];
    }
    const Source up2(device, want.up[4]);
    const Target result = h.target(kWidth / 2, kHeight / 2, kHalf);
    h.submit([&](VkCommandBuffer c) { h.passes.bloomCombine(c, s, kScreen, up2, result); });
    h.nominal("result", result, half(want.result));

    const auto fault = [&](const char* name, const gamevk::DisplaySettings& f, VkImageView from,
                           VkImageView emitted) {
        h.submit([&](VkCommandBuffer c) { h.passes.bloomBuild(c, f, from, emitted, position, build); });
        h.control(name, build, wantBuild);
    };
    fault("no_emissive", s, blur2, black);
    fault("wider_emissive", s, blur2, wideTarget.sampledView());
    gamevk::DisplaySettings noSky = s;
    noSky.bloom[3] = 1;
    fault("no_sky_scale", noSky, blur2, emissive);
    fault("from_blur_h", s, blurH, emissive);
    const Target smallBuild = h.target(kWidth / 2, kHeight / 2, kByte);
    h.submit([&](VkCommandBuffer c) { h.passes.bloomBuild(c, s, blur2, emissive, position, smallBuild); });
    h.narrow("rgba8_build", smallBuild, wantBuild);
    h.submit([&](VkCommandBuffer c) { h.passes.bloomCombine(c, s, kScreen, up2, smallBuild); });
    h.narrow("rgba8_result", smallBuild, half(want.result));
    return h.outcome();
}

struct WrapSampler
{
    VkDevice device;
    VkSampler sampler{};
    WrapSampler(VkDevice device, float anisotropy) : device(device)
    {
        VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        info.magFilter = info.minFilter = VK_FILTER_LINEAR;
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        info.addressModeU = info.addressModeV = info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        info.anisotropyEnable = anisotropy > 1;
        info.maxAnisotropy = anisotropy;
        info.maxLod = VK_LOD_CLAMP_NONE;
        require(vkCreateSampler(device, &info, nullptr, &sampler), "fixture sampler");
    }
    ~WrapSampler() { vkDestroySampler(device, sampler, nullptr); }
    WrapSampler(const WrapSampler&) = delete;
};

offscreen::Outcome combine(const offscreen::Device& device)
{
    using namespace display;
    Harness h{device, "display_combine"};
    const fixture::Inputs in;
    const gamevk::DisplaySettings s = settings(in);
    const fixture::Chain chain = fixture::run(in);
    const Source scene(device, chain.shaftImages.combined), bloomImage(device, chain.bloomImages.result),
        noise(device, in.noiseImage), empty(device, Image(kWidth / 2, kHeight / 2, Format::half));
    const WrapSampler wrap(device.device, 1);
    const Target out = h.target(kWidth, kHeight, kHalf);
    const Expected want{chain.combined, {}, {}};
    const auto draw = [&](const gamevk::DisplaySettings& f, VkImageView bloomView, const Target& target) {
        h.submit([&](VkCommandBuffer c) {
            h.passes.combine(c, f, scene, bloomView, noise, wrap.sampler, target);
        });
    };
    draw(s, bloomImage, out);
    h.nominal("combined", out, want);
    gamevk::DisplaySettings gated = s;
    gated.flags &= ~2u;
    Display d = in.display;
    d.flags &= ~2u;
    draw(gated, bloomImage, out);
    h.nominal("gated", out,
        {finalCombine(chain.shaftImages.combined, chain.bloomImages.result, d, in.camera), {}, {}});
    h.control("gate_off", out, want);
    draw(s, empty, out);
    h.control("before_bloom", out, want);
    gamevk::DisplaySettings noFlare = s;
    noFlare.flareBlend = 0;
    draw(noFlare, bloomImage, out);
    h.control("no_flare", out, want);
    gamevk::DisplaySettings noAces = s;
    noAces.flags &= ~1u;
    draw(noAces, bloomImage, out);
    h.control("no_aces", out, want);
    const Target small = h.target(kWidth, kHeight, kByte);
    draw(s, bloomImage, small);
    h.narrow("rgba8_target", small, want);
    return h.outcome();
}

offscreen::Outcome sprite(const offscreen::Device& device)
{
    using namespace display;
    Harness h{device, "display_sprite"};
    const fixture::Inputs in;
    const gamevk::DisplaySettings s = settings(in);
    const fixture::Chain chain = fixture::run(in);
    const Source scene(device, chain.shaftImages.combined), bloomImage(device, chain.bloomImages.result),
        noise(device, in.noiseImage), gradient(device, in.gradientImage), position(device, in.positionImage),
        open(device, Image(kWidth, kHeight, Format::half));
    const WrapSampler wrap(device.device, 1), base(device.device, 8);
    gamevk::DisplaySprite quad{};
    std::memcpy(quad.corners, in.flare.corners, 64);
    std::memcpy(quad.color, in.flare.color, 16);
    quad.image = gradient;
    quad.sampler = base.sampler;

    Expected want{chain.combined, {}, {}};
    std::vector<uint8_t> covered;
    flareSprite(want.value, in.positionImage, in.flare, in.camera, h.tolerance.edge, &covered, &want.skip);
    size_t pixels = 0, skipped = 0;
    for (size_t i = 0; i < covered.size(); ++i)
    {
        pixels += covered[i];
        skipped += want.skip[i];
    }
    std::printf("display_sprite: covered=%zu unscored=%zu\n", pixels, skipped);

    const Target out = h.target(kWidth, kHeight, kHalf);
    const auto combineInto = [&](VkCommandBuffer c) {
        h.passes.combine(c, s, scene, bloomImage, noise, wrap.sampler, out);
    };
    h.submit([&](VkCommandBuffer c) {
        combineInto(c);
        h.passes.sprite(c, s, quad, position, out);
    });
    h.nominal("with_sprite", out, want);
    h.submit([&](VkCommandBuffer c) {
        combineInto(c);
        h.passes.sprite(c, s, quad, position, out);
        combineInto(c);
    });
    h.control("before_combine", out, want);
    h.submit([&](VkCommandBuffer c) {
        combineInto(c);
        h.passes.sprite(c, s, quad, open, out);
    });
    h.control("no_hud_clip", out, want);
    const Target small = h.target(kWidth, kHeight, kByte);
    h.submit([&](VkCommandBuffer c) {
        h.passes.combine(c, s, scene, bloomImage, noise, wrap.sampler, small);
        h.passes.sprite(c, s, quad, position, small);
    });
    h.narrow("rgba8_target", small, want);
    return h.outcome();
}
}

HOST_PASS(display_shafts, shafts);
HOST_PASS(display_blur, blur);
HOST_PASS(display_bloom, bloom);
HOST_PASS(display_combine, combine);
HOST_PASS(display_sprite, sprite);
