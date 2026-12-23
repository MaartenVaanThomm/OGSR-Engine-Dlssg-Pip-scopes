// Pass "local_shadows": game/local_shadows draws the fixture's four volumes and
// every layer is compared with the CPU expectation of local_fixture.h, never
// with the pass's own output. The accumulation then runs over the drawn layers
// and must match the same expected image as the local_lights pass. Negative
// controls change what is drawn and must be detected.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "local_harness.h"

#include "level_gpu.h"
#include "local_shadows.h"

#include <cstdio>
#include <stdexcept>
#include <utility>

namespace
{
using namespace local_harness;
using local_fixture::Control;

struct Layers
{
    std::vector<std::vector<uint32_t>> tile; // edge x edge codes
    size_t outside = 0;                      // texels past a tile that are not clear
};

std::vector<uint32_t> readLayer(const offscreen::Device& device, const gamevk::LocalShadowArray& array, uint32_t layer)
{
    const size_t texels = size_t{array.edge()} * array.edge();
    gamevk::MappedBuffer buffer(device.device);
    buffer.ensure(device.memory, texels * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    device.submit([&](VkCommandBuffer command) {
        array.transition(command, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
            VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, layer, 1};
        copy.imageExtent = {array.edge(), array.edge(), 1};
        vkCmdCopyImageToBuffer(command, array.image(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer.buffer, 1, &copy);
        VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.memoryBarrierCount = 1;
        dependency.pMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(command, &dependency);
        array.transition(command, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    });
    buffer.invalidate();
    std::vector<uint32_t> codes(texels);
    std::memcpy(codes.data(), buffer.mapped, texels * 4);
    for (uint32_t& code : codes)
        code &= 0xffffffu;
    return codes;
}

offscreen::Outcome run(const offscreen::Device& device)
{
    local_fixture::Tolerance tolerance;
    if (!local_fixture::load(LOCAL_LIGHTS_TOLERANCE, tolerance))
        throw std::runtime_error("cannot read the tolerance file");
    local_fixture::Scene nominal;
    local_fixture::build(nominal);
    std::vector<local_fixture::ShadowLayer> expected;
    for (uint32_t v = 0; v < local_fixture::kVolumes; ++v)
        expected.push_back(local_fixture::expectedShadow(nominal, v, Control::None, tolerance));

    Harness harness(device);
    gamevk::Textures level(device.physical, device.device, device.queue, device.family, 1, {});
    {
        const local_fixture::Texture texels = local_fixture::alphaTexture();
        constexpr uint32_t edge = local_fixture::kTextureEdge;
        level_texture::Image image;
        image.width = image.height = edge;
        image.format = level_texture::Format::RGBA8;
        image.mips = {{edge, edge, texels.texels.data(), edge * 4, size_t{edge} * edge * 4}};
        level.upload(image);
        level.seal();
    }
    gamevk::LocalShadowPass pass(device.physical, device.device);

    const auto draw = [&](Control control) {
        local_fixture::Scene scene;
        local_fixture::build(scene);
        const gamevk::LevelGpu geometry(device.physical, device.device, device.queue, device.family, scene.level);
        if (control == Control::RemoveCaster) // the recorder walks the items
        {
            ++scene.volumes[0].graph.order.items;
            --scene.volumes[0].graph.order.count;
        }
        if (control == Control::SwapSlices)
            std::swap(scene.volumes[0].graph, scene.volumes[1].graph);
        gamevk::CasterInputs inputs;
        inputs.meshes = &scene.mesh;
        inputs.meshCount = 1;
        inputs.level = &geometry;
        inputs.levelTextures = &level;
        const VkCullModeFlags cull = control == Control::SunCull ? VK_CULL_MODE_NONE : VK_CULL_MODE_BACK_BIT;
        device.submit(
            [&](VkCommandBuffer command) { pass.record(command, scene.local, inputs, harness.shadows, cull); });
        Layers out;
        for (uint32_t v = 0; v < local_fixture::kVolumes; ++v)
        {
            const std::vector<uint32_t> codes = readLayer(device, harness.shadows, v);
            const size_t edge = expected[v].edge;
            std::vector<uint32_t> tile(edge * edge);
            for (size_t y = 0; y < local_fixture::kArrayEdge; ++y)
                for (size_t x = 0; x < local_fixture::kArrayEdge; ++x)
                {
                    const uint32_t code = codes[y * local_fixture::kArrayEdge + x];
                    if (x < edge && y < edge)
                        tile[y * edge + x] = code;
                    else
                        out.outside += code != local_fixture::kClearCode;
                }
            out.tile.push_back(std::move(tile));
        }
        return out;
    };

    // Controls reuse the array, so the nominal layers are drawn again before the
    // accumulation.
    const Layers first = draw(Control::None);
    offscreen::Outcome outcome{first.outside == 0, offscreen::hash(nullptr, 0)};
    for (uint32_t v = 0; v < local_fixture::kVolumes; ++v)
    {
        size_t covered = 0, unscored = 0;
        for (size_t i = 0; i < expected[v].code.size(); ++i)
        {
            covered += expected[v].code[i] != local_fixture::kClearCode;
            unscored += !expected[v].scored[i];
        }
        const uint32_t wrong = local_fixture::differing(expected[v], first.tile[v].data(), tolerance);
        std::printf("local_shadows: volume %u edge=%u covered=%zu unscored=%zu wrong=%u\n", v, expected[v].edge,
            covered, unscored, wrong);
        outcome.passed &= !wrong && unscored <= covered * tolerance.maxUnscored;
        outcome.digest = offscreen::hash(first.tile[v].data(), first.tile[v].size() * 4, outcome.digest);
    }
    std::printf("local_shadows: texels drawn outside a tile=%zu\n", first.outside);

    for (const Control control : {Control::SunCull, Control::RemoveCaster, Control::SwapSlices})
    {
        const Layers planted = draw(control);
        uint32_t wrong = 0;
        for (uint32_t v = 0; v < local_fixture::kVolumes; ++v)
            wrong += local_fixture::differing(expected[v], planted.tile[v].data(), tolerance);
        const bool detected = wrong >= tolerance.minControlPixels;
        std::printf("local_shadows: control %s wrong=%u %s\n", local_fixture::name(control), wrong,
            detected ? "detected" : "MISSED");
        outcome.passed &= detected;
    }

    outcome.passed &= draw(Control::None).tile == first.tile;
    const local_fixture::LightImage image =
        local_fixture::expectedLight(nominal, expected, Control::None, tolerance);
    const std::vector<uint8_t> bytes = harness.render(Control::None);
    const uint32_t wrong = local_fixture::differing(image, rgb(bytes).data(), tolerance);
    std::printf("local_shadows: accumulation over the drawn layers wrong=%u\n", wrong);
    outcome.passed &= !wrong;
    outcome.digest = offscreen::hash(bytes.data(), bytes.size(), outcome.digest);
    offscreen::write(device, "accum.rgba16f", bytes.data(), bytes.size());
    return outcome;
}
}

HOST_PASS(local_shadows, run);
