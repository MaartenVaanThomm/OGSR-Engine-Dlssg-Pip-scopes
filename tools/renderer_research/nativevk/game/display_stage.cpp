// See display_stage.h.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "display_stage.h"

#include "buffers.h"
#include "display_chain.h"
#include "emissive.h"
#include "gpu_pass.h"
#ifdef R5VK_PLANTED
#include "planted.h"
#endif
#include "scene_encode.h"
#include "second_order.h"
#include "textures.h"
#include "tracers.h"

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
    TracerPass tracers;
    MappedBuffer readback;
    VkExtent2D extent{};
    bool captured = false;

    State(VkPhysicalDevice physical, VkDevice device, float mipBias)
        : physical(physical), device(device), encode(physical, device, VK_FORMAT_R16G16B16A16_SFLOAT),
          second(physical, device, mipBias), tracers(physical, device),
          readback(device)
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

DisplayStage::DisplayStage(VkPhysicalDevice physical, VkDevice device, float mipBias)
    : state_(std::make_unique<State>(physical, device, mipBias))
{
}
DisplayStage::~DisplayStage() = default;

void DisplayStage::record(VkCommandBuffer command, const DisplayStageInputs& in)
{
    State& s = *state_;
    if (!in.frame || !in.frame->viewCount || !in.chain || !in.frameImages || !in.levelTextures)
        throw std::runtime_error("display stage: incomplete inputs");
    const vk_frame::View* source = &in.frame->views[0];
    if (!source->display || !source->scene || !source->deferred)
        throw std::runtime_error("display stage: view lacks display, scene or deferred data");
    const vk_frame::Frame* drawn = in.frame;
#ifdef R5VK_PLANTED
    // Changed copies of the borrowed frame, for the planted faults only.
    vk_frame::Frame frameCopy = *in.frame;
    vk_frame::View viewCopy = *source;
    vk_frame::Display displayCopy = *source->display;
    vk_frame::Forward forwardCopy{};
    vk_frame::Blended blendedCopy{};
    std::vector<vk_frame::ForwardDraw> dry;
    std::vector<vk_frame::PassItem> lists[3];
    if (planted::v5("exposure_110"))
    {
        displayCopy.exposure *= 1.1f;
        ++planted::switched;
    }
    if (planted::v5("no_shafts"))
    {
        planted::switched += displayCopy.shafts != nullptr;
        displayCopy.shafts = nullptr;
    }
    if (planted::v5("no_bloom"))
    {
        planted::switched += (displayCopy.flags & 2u) != 0;
        displayCopy.flags &= ~2u;
    }
    if (planted::v5("no_sprite"))
    {
        planted::switched += displayCopy.flare != nullptr;
        displayCopy.flare = nullptr;
    }
    if (planted::v5("no_water") && viewCopy.forward)
    {
        forwardCopy = *viewCopy.forward;
        for (uint32_t i = 0; i < forwardCopy.count; ++i)
            if (forwardCopy.draws[i].level.mode != static_cast<uint32_t>(level_forward::Kind::Water))
                dry.push_back(forwardCopy.draws[i]);
        planted::switched += forwardCopy.count - static_cast<uint32_t>(dry.size());
        forwardCopy.draws = dry.data();
        forwardCopy.count = static_cast<uint32_t>(dry.size());
        viewCopy.forward = &forwardCopy;
    }
    if (planted::v5("no_particles") && viewCopy.blended)
    {
        blendedCopy = *viewCopy.blended;
        vk_frame::PassList* all[3]{&blendedCopy.additive, &blendedCopy.sorted, &blendedCopy.distort};
        for (uint32_t list = 0; list < 3; ++list)
        {
            for (uint32_t i = 0; i < all[list]->count; ++i)
                if (all[list]->items[i].kind == static_cast<uint32_t>(vk_frame::ItemKind::Transparent))
                    lists[list].push_back(all[list]->items[i]);
            planted::switched += all[list]->count - static_cast<uint32_t>(lists[list].size());
            all[list]->items = lists[list].data();
            all[list]->count = static_cast<uint32_t>(lists[list].size());
        }
        viewCopy.blended = &blendedCopy;
    }
    viewCopy.display = &displayCopy;
    frameCopy.views = &viewCopy;
    frameCopy.viewCount = 1;
    source = &viewCopy;
    drawn = &frameCopy;
#endif
    const vk_frame::View& view = *source;

    s.captured = in.capture;
    s.extent = in.extent;
    if (in.capture)
        s.readback.ensure(s.memory, s.offset(dumpCount), VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);

    bool encodeFirst = true, encodeAfter = false;
#ifdef R5VK_PLANTED
    encodeFirst = !planted::v5("blend_linear"); // blends on linear values
    encodeAfter = !encodeFirst || planted::v5("encode_twice");
    planted::switched += planted::v5("blend_linear") || planted::v5("encode_twice");
#endif
    if (encodeFirst)
        s.encode.record(command, in.scene, in.sceneView, in.extent);

    SecondOrderInputs second;
    second.frame = drawn;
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
    if (encodeAfter)
    {
        // The pass owns one copy image and set; both recordings read what the scene then holds.
        s.encode.record(command, in.scene, in.sceneView, in.extent);
    }
    if (in.capture)
        s.copy(command, in.scene, kColor, Encoded);

    std::vector<VkImageView> images(in.frame->imageCount);
    for (uint32_t i = 0; i < in.frame->imageCount; ++i)
        images[i] = in.frameImages->view(i);
    EmissiveInputs emissive;
    emissive.emissive = view.emissive;
    emissive.viewProjection = view.scene->vp;
    emissive.hudViewProjection = view.scene->handsProjection;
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
    // R4 draws the tracers after phase_pp, over the final image.
    if (view.display->tracers)
    {
        layout(command, in.output, kColor, kColor);
        TracerInputs tracer;
        tracer.batch = view.display->tracers;
        tracer.frameImages = in.frameImages;
        tracer.position = in.position;
        tracer.viewProjection = view.scene->vp;
        tracer.view = view.deferred->view;
        tracer.output = in.outputView;
        tracer.extent = in.extent;
        s.tracers.record(command, tracer);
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
