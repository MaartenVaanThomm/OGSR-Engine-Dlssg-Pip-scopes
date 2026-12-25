// See display_stage.h.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "display_stage.h"

#include "buffers.h"
#include "display_chain.h"
#include "emissive.h"
#include "gpu_pass.h"
#include "scene_encode.h"
#include "second_order.h"
#include "textures.h"

#include <cstring>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace gamevk
{
namespace
{
constexpr auto kColor = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
constexpr auto kRead = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
constexpr auto kSource = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;

void layout(VkCommandBuffer command, VkImage image, VkImageLayout from, VkImageLayout to)
{
    VkImageMemoryBarrier2 change{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    change.srcStageMask = change.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    change.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    change.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    change.oldLayout = from;
    change.newLayout = to;
    change.srcQueueFamilyIndex = change.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    change.image = image;
    change.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &change;
    vkCmdPipelineBarrier2(command, &dependency);
}

enum Dump : uint32_t { Encoded, Toned, Combined, Output, Presented, Exposure, dumpCount };
constexpr const char* kNames[dumpCount] = {"main.scene.encoded.raw", "main.display.toned.raw",
    "main.display.combined.raw", "main.display.output.raw", "main.display.presented.raw", "main.exposure.raw"};
}

struct DisplayStage::State
{
    VkPhysicalDevice physical;
    VkDevice device;
    VkPhysicalDeviceMemoryProperties memory{};
    SceneEncode encode;
    SecondOrder second;
    MappedBuffer readback;
    VkExtent2D extent{};
    bool captured = false;

    State(VkPhysicalDevice physical, VkDevice device)
        : physical(physical), device(device), encode(physical, device, VK_FORMAT_R16G16B16A16_SFLOAT),
          second(physical, device), readback(device)
    {
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);
    }

    VkDeviceSize bytes(uint32_t dump) const
    {
        const VkDeviceSize pixels = VkDeviceSize(extent.width) * extent.height;
        return dump == Exposure ? 4 : dump <= Combined ? pixels * 8 : pixels * 4;
    }
    VkDeviceSize offset(uint32_t dump) const
    {
        VkDeviceSize at = 0;
        for (uint32_t i = 0; i < dump; ++i)
            at += bytes(i);
        return at;
    }
    // The image is in `current` and left there.
    void copy(VkCommandBuffer command, VkImage image, VkImageLayout current, Dump dump)
    {
        layout(command, image, current, kSource);
        VkBufferImageCopy region{};
        region.bufferOffset = offset(dump);
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {dump == Exposure ? 1 : extent.width, dump == Exposure ? 1 : extent.height, 1};
        vkCmdCopyImageToBuffer(command, image, kSource, readback.buffer, 1, &region);
        layout(command, image, kSource, current);
        VkMemoryBarrier2 host{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        host.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        host.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        host.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
        host.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.memoryBarrierCount = 1;
        dependency.pMemoryBarriers = &host;
        vkCmdPipelineBarrier2(command, &dependency);
    }
};

DisplayStage::DisplayStage(VkPhysicalDevice physical, VkDevice device)
    : state_(std::make_unique<State>(physical, device))
{
}
DisplayStage::~DisplayStage() = default;

void DisplayStage::record(VkCommandBuffer command, const DisplayStageInputs& in)
{
    State& s = *state_;
    if (!in.frame || !in.frame->viewCount || !in.chain || !in.frameImages || !in.levelTextures)
        throw std::runtime_error("display stage: incomplete inputs");
    const vk_frame::View& view = in.frame->views[0];
    if (!view.display || !view.scene || !view.deferred)
        throw std::runtime_error("display stage: view lacks display, scene or deferred data");

    s.captured = in.capture;
    s.extent = in.extent;
    if (in.capture)
        s.readback.ensure(s.memory, s.offset(dumpCount), VK_BUFFER_USAGE_TRANSFER_DST_BIT);

    s.encode.record(command, in.scene, in.sceneView, in.extent);

    SecondOrderInputs second;
    second.frame = in.frame;
    second.level = in.level;
    second.levelTextures = in.levelTextures;
    second.frameImages = in.frameImages;
    second.cubes = in.cubes;
    second.environment = in.environment;
    second.sky[0] = in.sky[0];
    second.sky[1] = in.sky[1];
    second.scene = in.scene;
    second.sceneView = in.sceneView;
    second.position = in.position;
    second.accum = in.accum;
    second.depth = in.depth;
    second.extent = in.extent;
    s.second.record(command, second);
    if (in.capture)
        s.copy(command, in.scene, kColor, Encoded);

    std::vector<VkImageView> images(in.frame->imageCount);
    for (uint32_t i = 0; i < in.frame->imageCount; ++i)
        images[i] = in.frameImages->view(i);
    EmissiveInputs emissive;
    emissive.emissive = view.emissive;
    emissive.viewProjection = view.scene->vp;
    emissive.meshes = in.frame->meshes;
    emissive.meshCount = in.frame->meshCount;
    emissive.frameImages = in.frameImages;
    emissive.sampler = in.levelTextures->sampler();

    vk_display::View camera{};
    std::memcpy(camera.viewProjection, view.scene->vp, sizeof(camera.viewProjection));
    // Row vectors: the view matrix's columns are the camera axes in world space.
    const float* m = view.deferred->view;
    for (uint32_t axis = 0; axis < 3; ++axis)
    {
        camera.eye[axis] = -(m[12] * m[axis * 4] + m[13] * m[axis * 4 + 1] + m[14] * m[axis * 4 + 2]);
        camera.eyeDirection[axis] = m[axis * 4 + 2];
    }

    DisplayChainFrame frame{};
    frame.slot = in.slot;
    frame.extent = in.extent;
    frame.scene = in.sceneView;
    frame.position = in.position;
    frame.depth = in.depth;
    frame.output = in.outputView;
    frame.display = view.display;
    frame.view = &camera;
    frame.images = images;
    frame.imageSampler = in.frameImages->sampler();
    frame.emissive = view.sections & vk_frame::Section::emissive && view.emissive ? &emissive : nullptr;
    frame.sceneGeneration = in.frame->sceneGeneration;
    if (in.capture)
        frame.afterCombine = [&](VkCommandBuffer cmd, const Target& combined) {
            s.copy(cmd, combined.image(), kRead, Combined);
        };
    layout(command, in.scene, kColor, kRead);
    in.chain->record(command, frame);
    layout(command, in.scene, kRead, kColor);
    if (in.capture)
    {
        s.copy(command, in.chain->image("toned")->image(), kRead, Toned);
        s.copy(command, in.chain->scale().image(), kRead, Exposure);
        s.copy(command, in.output, kColor, Output);
    }
}

void DisplayStage::capturePresented(VkCommandBuffer command, VkImage output)
{
    if (state_->captured)
        state_->copy(command, output, kColor, Presented);
}

void DisplayStage::write(const std::filesystem::path& directory) const
{
    const State& s = *state_;
    if (!s.captured)
        return;
    s.readback.invalidate();
    for (uint32_t i = 0; i < dumpCount; ++i)
    {
        std::ofstream file(directory / kNames[i], std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(s.readback.mapped + s.offset(i)),
            static_cast<std::streamsize>(s.bytes(i)));
        file.close();
        if (!file)
            throw std::runtime_error("display capture write");
    }
}
}
