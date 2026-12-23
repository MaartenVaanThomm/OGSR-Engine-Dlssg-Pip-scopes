// Pass "local_lights": game/local_lights accumulates the fixture's five lights
// over a synthetic G-buffer, with shadow layers and cookies; the RGBA16F result
// is compared with the CPU expectation of local_fixture.h, never with the
// pass's own output. The shadow layers are the CPU expectation too, so this
// pass scores the accumulation only. Negative controls change what the pass is
// given and must be detected against the unchanged expectation.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "host.h"

#include "buffers.h"
#include "local_fixture.h"
#include "local_lights.h"
#include "local_shadow_array.h"
#include "textures.h"

#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace
{
using local_fixture::Control;
constexpr uint32_t kWidth = local_fixture::kWidth, kHeight = local_fixture::kHeight;
constexpr size_t kPixels = size_t{kWidth} * kHeight;

// A sampled 2D image filled from memory, in SHADER_READ_ONLY_OPTIMAL.
struct Plane
{
    VkDevice device;
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
    explicit Plane(const offscreen::Device& d, VkFormat format, const void* texels, size_t bytes) : device(d.device)
    {
        using gamevk::require;
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = format;
        info.extent = {kWidth, kHeight, 1};
        info.mipLevels = info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        require(vkCreateImage(device, &info, nullptr, &image), "create G-buffer plane");
        VkMemoryRequirements requirements{};
        vkGetImageMemoryRequirements(device, image, &requirements);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex =
            gamevk::memoryType(d.memory, requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        require(vkAllocateMemory(device, &allocation, nullptr, &memory), "allocate G-buffer plane");
        require(vkBindImageMemory(device, image, memory, 0), "bind G-buffer plane");
        VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        viewInfo.image = image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = format;
        viewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        require(vkCreateImageView(device, &viewInfo, nullptr, &view), "create G-buffer view");

        gamevk::MappedBuffer staging(device);
        staging.ensure(d.memory, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        std::memcpy(staging.mapped, texels, bytes);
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
            barrier.subresourceRange = viewInfo.subresourceRange;
            VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            dependency.imageMemoryBarrierCount = 1;
            dependency.pImageMemoryBarriers = &barrier;
            vkCmdPipelineBarrier2(command, &dependency);
            VkBufferImageCopy copy{};
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            copy.imageExtent = info.extent;
            vkCmdCopyBufferToImage(command, staging.buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            vkCmdPipelineBarrier2(command, &dependency);
        });
    }
    ~Plane()
    {
        if (view) vkDestroyImageView(device, view, nullptr);
        if (image) vkDestroyImage(device, image, nullptr);
        if (memory) vkFreeMemory(device, memory, nullptr);
    }
    Plane(const Plane&) = delete;
    Plane& operator=(const Plane&) = delete;
};

uint16_t half(float value) // exact values only
{
    uint32_t bits;
    std::memcpy(&bits, &value, 4);
    if (!(bits & 0x7fffffffu))
        return static_cast<uint16_t>(bits >> 16);
    return static_cast<uint16_t>(((bits >> 16) & 0x8000u) | ((((bits >> 23) & 0xffu) - 112u) << 10) |
        ((bits >> 13) & 0x3ffu));
}
float fromHalf(uint16_t h)
{
    const uint32_t sign = h >> 15, exponent = (h >> 10) & 31u, mantissa = h & 1023u;
    float value;
    if (exponent == 31)
        value = mantissa ? NAN : INFINITY;
    else if (exponent == 0)
        value = std::ldexp(static_cast<float>(mantissa), -24);
    else
        value = std::ldexp(static_cast<float>(mantissa + 1024), static_cast<int>(exponent) - 25);
    return sign ? -value : value;
}

struct GBuffer
{
    std::vector<uint32_t> id;
    std::vector<uint8_t> albedo;
    std::vector<uint16_t> position;
    GBuffer() : id(kPixels), albedo(kPixels * 4), position(kPixels * 4)
    {
        const float word = [] {
            float f;
            std::memcpy(&f, &local_fixture::kSurfaceWord, 4);
            return f;
        }();
        for (size_t at = 0; at < kPixels; ++at)
        {
            id[at] = local_fixture::objectId(static_cast<uint32_t>(at % kWidth));
            std::memcpy(&albedo[at * 4], local_fixture::kAlbedoGloss, 4);
            position[at * 4] = half(local_fixture::kNormalEncoded[0]);
            position[at * 4 + 1] = half(local_fixture::kNormalEncoded[1]);
            position[at * 4 + 2] = half(local_fixture::kReceiverZ);
            position[at * 4 + 3] = half(word);
        }
    }
};

struct Harness
{
    const offscreen::Device& device;
    GBuffer data;
    Plane id, albedo, position;
    gamevk::Textures cookies;
    gamevk::LocalShadowArray shadows;
    gamevk::Target out;
    gamevk::LocalLightPass pass;

    explicit Harness(const offscreen::Device& d)
        : device(d), id(d, VK_FORMAT_R32_UINT, data.id.data(), kPixels * 4),
          albedo(d, VK_FORMAT_R8G8B8A8_UNORM, data.albedo.data(), kPixels * 4),
          position(d, VK_FORMAT_R16G16B16A16_SFLOAT, data.position.data(), kPixels * 8),
          cookies(d.physical, d.device, d.queue, d.family, 2, {}),
          shadows(d.physical, d.device, local_fixture::kArrayEdge, local_fixture::kVolumes),
          out(d.physical, d.device, VK_FORMAT_R16G16B16A16_SFLOAT, kWidth, kHeight), pass(d.physical, d.device)
    {
        constexpr uint32_t edge = local_fixture::kTextureEdge;
        for (uint32_t image = 0; image < 2; ++image)
        {
            const local_fixture::Texture texels = local_fixture::cookieTexture(image);
            level_texture::Image upload;
            upload.id = image;
            upload.width = upload.height = edge;
            upload.format = level_texture::Format::RGBA8;
            upload.mips = {{edge, edge, texels.texels.data(), edge * 4, size_t{edge} * edge * 4}};
            cookies.upload(upload);
        }
        cookies.seal();
    }

    void uploadShadows(const std::vector<local_fixture::ShadowLayer>& layers)
    {
        constexpr size_t edge = local_fixture::kArrayEdge, texels = edge * edge;
        gamevk::MappedBuffer staging(device.device);
        staging.ensure(device.memory, texels * 4 * layers.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        auto* out32 = reinterpret_cast<uint32_t*>(staging.mapped);
        std::vector<VkBufferImageCopy> copies;
        for (size_t layer = 0; layer < layers.size(); ++layer)
        {
            uint32_t* slice = out32 + layer * texels;
            for (size_t i = 0; i < texels; ++i)
                slice[i] = local_fixture::kClearCode;
            for (size_t y = 0; y < layers[layer].edge; ++y)
                std::memcpy(slice + y * edge, &layers[layer].code[y * layers[layer].edge], layers[layer].edge * 4);
            VkBufferImageCopy copy{};
            copy.bufferOffset = layer * texels * 4;
            copy.imageSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, static_cast<uint32_t>(layer), 1};
            copy.imageExtent = {local_fixture::kArrayEdge, local_fixture::kArrayEdge, 1};
            copies.push_back(copy);
        }
        staging.flush();
        device.submit([&](VkCommandBuffer command) {
            shadows.transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            vkCmdCopyBufferToImage(command, staging.buffer, shadows.image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                static_cast<uint32_t>(copies.size()), copies.data());
            shadows.transition(command, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
        });
    }

    std::vector<uint8_t> render(Control control)
    {
        local_fixture::Scene scene;
        local_fixture::build(scene);
        if (control == Control::RowMatrices) // the pass transposes, so this arrives untransposed
            for (vk_frame::LocalVolume& v : scene.volumes)
                for (float* m : {v.shadow, v.lmap})
                    for (int i = 0; i < 4; ++i)
                        for (int j = i + 1; j < 4; ++j)
                            std::swap(m[i * 4 + j], m[j * 4 + i]);
        if (control == Control::SwapCookie)
            for (vk_frame::LocalVolume& v : scene.volumes)
                if (v.cookie != vk_frame::unused)
                    v.cookie = v.cookie == local_fixture::kCookieA ? local_fixture::kCookieB : local_fixture::kCookieA;

        const float view[16]{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        float projection[16]{};
        projection[0] = local_fixture::kProjectionX;
        projection[5] = local_fixture::kProjectionY;
        projection[10] = 1.f;
        projection[11] = 1.f;
        projection[14] = -0.1f;
        gamevk::LocalLightInputs in;
        in.view = view;
        in.projection = projection;
        in.response = local_fixture::kResponse;
        in.lights = scene.lights;
        in.lightCount = local_fixture::kLights;
        in.local = control == Control::NoLocalShadows ? nullptr : &scene.local;
        in.shadows = shadows.arrayView();
        in.frameImages = &cookies;
        in.objectId = id.view;
        in.albedoGloss = albedo.view;
        in.position = position.view;
        device.submit([&](VkCommandBuffer command) { pass.record(command, in, out); });
        return offscreen::readback(device, out, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    }
};

std::vector<float> rgb(const std::vector<uint8_t>& bytes)
{
    std::vector<float> values(kPixels * 3);
    for (size_t at = 0; at < kPixels; ++at)
    {
        uint16_t h[4];
        std::memcpy(h, &bytes[at * 8], 8);
        for (int c = 0; c < 3; ++c)
            values[at * 3 + c] = fromHalf(h[c]);
    }
    return values;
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
    const local_fixture::LightImage expected =
        local_fixture::expectedLight(scene, layers, Control::None, tolerance);

    Harness harness(device);
    harness.uploadShadows(layers);
    const std::vector<uint8_t> bytes = harness.render(Control::None);
    const std::vector<float> measured = rgb(bytes);

    size_t unscored = 0, background = 0;
    double worst = 0;
    for (size_t at = 0; at < kPixels; ++at)
    {
        if (!expected.scored[at])
        {
            ++unscored;
            continue;
        }
        background += !local_fixture::objectId(static_cast<uint32_t>(at % kWidth));
        for (size_t c = 0; c < 3; ++c)
        {
            const double want = expected.rgb[at * 3 + c];
            const double limit = tolerance.absolute + tolerance.relative * want + expected.slack[at * 3 + c];
            worst = std::max(worst, std::abs(measured[at * 3 + c] - want) / limit);
        }
    }
    const uint32_t wrong = local_fixture::differing(expected, measured.data(), tolerance);
    const bool scored = unscored <= kPixels * tolerance.maxUnscored;
    std::printf("local_lights: pixels=%zu unscored=%zu background=%zu wrong=%u worst_of_limit=%.2f\n", kPixels,
        unscored, background, wrong, worst);
    bool passed = !wrong && scored;

    for (const Control control : {Control::NoLocalShadows, Control::RowMatrices, Control::SwapCookie})
    {
        const uint32_t differ =
            local_fixture::differing(expected, rgb(harness.render(control)).data(), tolerance);
        const bool detected = differ >= tolerance.minControlPixels;
        std::printf("local_lights: control %s wrong=%u %s\n", local_fixture::name(control), differ,
            detected ? "detected" : "MISSED");
        passed &= detected;
    }
    // The first frame again: the controls must not leave state behind.
    passed &= harness.render(Control::None) == bytes;

    offscreen::write(device, "accum.rgba16f", bytes.data(), bytes.size());
    offscreen::write(device, "expected.rgb32f", expected.rgb.data(), expected.rgb.size() * 4);
    return {passed, offscreen::hash(bytes.data(), bytes.size())};
}
}

HOST_PASS(local_lights, run);
