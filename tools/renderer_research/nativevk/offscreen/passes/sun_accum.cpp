// Pass "sun_accum": the sun and the local lights in one accumulation through
// game/local_lights, over the G-buffer and lights of the local_lights pass plus
// the cascade maps of sun_accum_fixture.h. Both are compared with the CPU
// expectation at sun quality 0 and 4; with the sun off the output must be the
// approved local_lights image, byte for byte. Negative controls change what the
// pass is given and must be detected against the unchanged expectation.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "local_harness.h"
#include "sun_accum_fixture.h"

#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace
{
using namespace local_harness;
namespace fx = sun_accum_fixture;

constexpr uint64_t kApprovedLocalLights = 0xf65ff94874a85521ull;

// A D24S8 2D image with a depth view, in DEPTH_STENCIL_READ_ONLY_OPTIMAL after
// an upload: a cascade map as SunShadowPass leaves it.
struct DepthMap
{
    VkDevice device;
    uint32_t edge;
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
    DepthMap(const offscreen::Device& d, uint32_t size) : device(d.device), edge(size)
    {
        using gamevk::require;
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = VK_FORMAT_D24_UNORM_S8_UINT;
        info.extent = {edge, edge, 1};
        info.mipLevels = info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
            VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT; // for the read-only depth layout
        require(vkCreateImage(device, &info, nullptr, &image), "create cascade map");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device, image, &requirements);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex =
            gamevk::memoryType(d.memory, requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        require(vkAllocateMemory(device, &allocation, nullptr, &memory), "allocate cascade map");
        require(vkBindImageMemory(device, image, memory, 0), "bind cascade map");
        VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        viewInfo.image = image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = info.format;
        viewInfo.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        require(vkCreateImageView(device, &viewInfo, nullptr, &view), "create cascade view");
    }
    ~DepthMap()
    {
        if (view) vkDestroyImageView(device, view, nullptr);
        if (image) vkDestroyImage(device, image, nullptr);
        if (memory) vkFreeMemory(device, memory, nullptr);
    }
    DepthMap(const DepthMap&) = delete;
    DepthMap& operator=(const DepthMap&) = delete;

    void upload(const offscreen::Device& d, const std::vector<uint32_t>& codes)
    {
        gamevk::MappedBuffer staging(d.device);
        staging.ensure(d.memory, codes.size() * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        std::memcpy(staging.mapped, codes.data(), codes.size() * 4);
        staging.flush();
        d.submit([&](VkCommandBuffer command) {
            VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            barrier.srcStageMask = barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
            barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            barrier.image = image;
            barrier.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT, 0, 1, 0, 1};
            VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            dependency.imageMemoryBarrierCount = 1;
            dependency.pImageMemoryBarriers = &barrier;
            vkCmdPipelineBarrier2(command, &dependency);
            VkBufferImageCopy copy{};
            copy.imageSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
            copy.imageExtent = {edge, edge, 1};
            vkCmdCopyBufferToImage(command, staging.buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
            vkCmdPipelineBarrier2(command, &dependency);
        });
    }
};

// nearest-texel resample of a square map
std::vector<uint32_t> resample(const std::vector<uint32_t>& codes, uint32_t from, uint32_t to)
{
    std::vector<uint32_t> out(size_t{to} * to);
    for (uint32_t y = 0; y < to; ++y)
        for (uint32_t x = 0; x < to; ++x)
            out[size_t{y} * to + x] = codes[size_t{y * from / to} * from + x * from / to];
    return out;
}

offscreen::Outcome run(const offscreen::Device& device)
{
    local_fixture::Tolerance tolerance;
    if (!local_fixture::load(LOCAL_LIGHTS_TOLERANCE, tolerance))
        throw std::runtime_error("cannot read the tolerance file");
    local_fixture::Scene scene;
    local_fixture::build(scene);
    std::vector<local_fixture::ShadowLayer> layers;
    for (uint32_t v = 0; v < local_fixture::kVolumes; ++v)
        layers.push_back(local_fixture::expectedShadow(scene, v, Control::None, tolerance));
    const local_fixture::LightImage local = local_fixture::expectedLight(scene, layers, Control::None, tolerance);

    Harness harness(device);
    harness.uploadShadows(layers);
    DepthMap map0(device, fx::kEdge[0]), map1(device, fx::kEdge[1]), map2(device, fx::kEdge[2]);
    DepthMap* const cascades[3]{&map0, &map1, &map2};
    for (uint32_t c = 0; c < 3; ++c)
        cascades[c]->upload(device, fx::map(c));
    const std::vector<float> rawDepth(kPixels, fx::cameraRawDepth()),
        shadingDepth(kPixels, 1.f - 0.1f / local_fixture::kReceiverZ);
    const Plane camera(device, VK_FORMAT_R32_SFLOAT, rawDepth.data(), kPixels * 4),
        shading(device, VK_FORMAT_R32_SFLOAT, shadingDepth.data(), kPixels * 4);

    const auto render = [&](uint32_t quality, fx::Fault fault, uint32_t sunActive) {
        vk_frame::SunShadows sun = fx::receiver(quality);
        if (fault == fx::Fault::WrongCascade)
            std::swap(sun.volume[0], sun.volume[1]);
        return harness.render(Control::None, [&](gamevk::LocalLightInputs& in) {
            in.sunActive = sunActive;
            in.sunColor = fx::kSunColor;
            in.sunDirection = fx::kSunDirection;
            in.unscaledSun = fx::kUnscaledSun;
            in.sun = fault == fx::Fault::NoSunShadow ? nullptr : &sun;
            for (uint32_t c = 0; c < 3; ++c)
                in.cascades[c] = cascades[c]->view;
            in.cameraDepth = fault == fx::Fault::GBufferDepth ? shading.view : camera.view;
        });
    };

    offscreen::Outcome outcome{true, offscreen::hash(nullptr, 0)};
    const std::vector<uint8_t> off = render(0, fx::Fault::None, 0);
    const uint64_t offHash = offscreen::hash(off.data(), off.size());
    std::printf("sun_accum: sun off %016llx %s local_lights\n", static_cast<unsigned long long>(offHash),
        offHash == kApprovedLocalLights ? "equals" : "DIFFERS from");
    outcome.passed &= offHash == kApprovedLocalLights;

    local_fixture::LightImage expected[2];
    std::vector<uint8_t> first;
    for (uint32_t i = 0; i < 2; ++i)
    {
        const uint32_t quality = i ? 4u : 0u;
        expected[i] = fx::expected(local, quality, fx::Fault::None, tolerance);
        const std::vector<uint8_t> bytes = render(quality, fx::Fault::None, 1);
        const std::vector<float> measured = rgb(bytes);
        size_t unscored = 0;
        double worst = 0;
        for (size_t at = 0; at < kPixels; ++at)
        {
            if (!expected[i].scored[at])
            {
                ++unscored;
                continue;
            }
            for (size_t c = 0; c < 3; ++c)
            {
                const double want = expected[i].rgb[at * 3 + c];
                const double limit = tolerance.absolute + tolerance.relative * want + expected[i].slack[at * 3 + c];
                worst = std::max(worst, std::abs(measured[at * 3 + c] - want) / limit);
            }
        }
        const uint32_t wrong = local_fixture::differing(expected[i], measured.data(), tolerance);
        std::printf("sun_accum: quality %u unscored=%zu wrong=%u worst_of_limit=%.2f\n", quality, unscored, wrong,
            worst);
        outcome.passed &= !wrong && unscored <= kPixels * tolerance.maxUnscored;
        outcome.digest = offscreen::hash(bytes.data(), bytes.size(), outcome.digest);
        offscreen::write(device, "accum_q" + std::to_string(quality) + ".rgba16f", bytes.data(), bytes.size());
        offscreen::write(device, "expected_q" + std::to_string(quality) + ".rgb32f", expected[i].rgb.data(),
            expected[i].rgb.size() * 4);
        if (!i)
            first = bytes;
    }

    const auto control = [&](fx::Fault fault) {
        const std::vector<float> planted = rgb(render(0, fault, 1));
        const uint32_t differ = local_fixture::differing(expected[0], planted.data(), tolerance);
        const bool detected = differ >= tolerance.minControlPixels;
        std::printf("sun_accum: control %s wrong=%u %s\n", fx::name(fault), differ, detected ? "detected" : "MISSED");
        outcome.passed &= detected;
    };
    control(fx::Fault::WrongCascade);
    control(fx::Fault::NoSunShadow);
    control(fx::Fault::GBufferDepth);

    // The quality 4 image must not match an expectation that reads the outside
    // of a map as lit: the edge reads really return 0.
    {
        const local_fixture::LightImage lit = fx::expected(local, 4, fx::Fault::OutsideLit, tolerance);
        const std::vector<float> measured = rgb(render(4, fx::Fault::None, 1));
        const uint32_t differ = local_fixture::differing(lit, measured.data(), tolerance);
        const bool detected = differ >= tolerance.minControlPixels;
        std::printf("sun_accum: control %s wrong=%u %s\n", fx::name(fx::Fault::OutsideLit), differ,
            detected ? "detected" : "MISSED");
        outcome.passed &= detected;
    }

    // Sun and local maps swapped, then restored.
    std::vector<local_fixture::ShadowLayer> swapped = layers;
    for (uint32_t v = 0; v < local_fixture::kVolumes; ++v)
        swapped[v].code = resample(fx::map(v % 3), fx::kEdge[v % 3], layers[v].edge);
    harness.uploadShadows(swapped);
    for (uint32_t c = 0; c < 3; ++c)
        cascades[c]->upload(device, resample(layers[c].code, layers[c].edge, fx::kEdge[c]));
    control(fx::Fault::SwappedMaps);
    harness.uploadShadows(layers);
    for (uint32_t c = 0; c < 3; ++c)
        cascades[c]->upload(device, fx::map(c));

    const bool repeated = render(0, fx::Fault::None, 1) == first;
    std::printf("sun_accum: second render %s\n", repeated ? "byte-equal" : "DIFFERS");
    outcome.passed &= repeated;
    return outcome;
}
}

HOST_PASS(sun_accum, run);
