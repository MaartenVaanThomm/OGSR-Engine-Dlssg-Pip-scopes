// See second_order.h.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "second_order.h"

#include "distortion.h"
#include "forward.h"
#include "gpu_pass.h"
#include "level_gpu.h"
#include "n7_spv.h"
#include "particle_spv.h"
#include "particles.h"
#include "textures.h"
#include "transparent.h"

#include <stdexcept>
#include <vector>

namespace gamevk
{
namespace
{
constexpr VkFormat kScene = VK_FORMAT_R16G16B16A16_SFLOAT, kMask = VK_FORMAT_R8G8B8A8_UNORM,
                   kDepth = VK_FORMAT_D32_SFLOAT;
constexpr auto kColorLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
constexpr auto kReadLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

// Every earlier access before every later one; with an image, its layout too.
void barrier(VkCommandBuffer command, VkImage image = VK_NULL_HANDLE, VkImageLayout from = kColorLayout,
    VkImageLayout to = kColorLayout)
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
    VkMemoryBarrier2 memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    memory.srcStageMask = memory.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    memory.srcAccessMask = change.srcAccessMask;
    memory.dstAccessMask = change.dstAccessMask;
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    if (image)
    {
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &change;
    }
    else
    {
        dependency.memoryBarrierCount = 1;
        dependency.pMemoryBarriers = &memory;
    }
    vkCmdPipelineBarrier2(command, &dependency);
}

void copy(VkCommandBuffer command, VkImage from, VkImage to, VkExtent2D extent)
{
    barrier(command, from, kColorLayout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkImageCopy region{};
    region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.extent = {extent.width, extent.height, 1};
    vkCmdCopyImage(command, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
        &region);
    barrier(command, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, kColorLayout);
}

void begin(VkCommandBuffer command, VkImageView color, VkImageView depth, VkExtent2D extent,
    const VkClearValue* clear = nullptr)
{
    VkRenderingAttachmentInfo attachment{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    attachment.imageView = color;
    attachment.imageLayout = kColorLayout;
    attachment.loadOp = clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    if (clear)
        attachment.clearValue = *clear;
    VkRenderingAttachmentInfo tested{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    tested.imageView = depth;
    tested.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    tested.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    tested.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea.extent = extent;
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &attachment;
    rendering.pDepthAttachment = depth ? &tested : nullptr;
    vkCmdBeginRendering(command, &rendering);
    setViewport(command, extent);
}
}

struct SecondOrder::State
{
    VkPhysicalDevice physical;
    VkDevice device;
    ForwardPass forward;
    Transparent transparent;
    Particles particles;
    Distortion distortion;
    std::unique_ptr<Target> scene, mask; // scene: the water copy, then the distortion output

    State(VkPhysicalDevice physical, VkDevice device, float mipBias)
        : physical(physical), device(device), forward(physical, device, mipBias),
          transparent(physical, device, mipBias, kScene, kMask, kDepth),
          particles(physical, device, mipBias,
              {{n7_spv::particle_VSMain, "VSMain"}, {particle_spv::PSMain, "PSMain"},
                  {n7_spv::particle_PSDistort, "PSDistort"}},
              kScene, kMask, kDepth),
          distortion(physical, device, kScene)
    {
    }

    void record(VkCommandBuffer command, const SecondOrderInputs& in)
    {
        if (!in.frame || in.view >= in.frame->viewCount)
            throw std::runtime_error("second order: missing frame");
        const vk_frame::View& v = in.frame->views[in.view];
        const vk_frame::Forward* f = v.forward;
        const vk_frame::Blended* b = v.blended;
        const bool drawForward = f && f->count;
        const bool drawScene = b && (b->additive.count || b->sorted.count);
        const bool drawDistort = b && b->distort.count;
        if (!drawForward && !drawScene && !drawDistort)
            return;
        if (!in.scene || !in.sceneView || !in.position || !in.depth || !in.extent.width || !in.extent.height)
            throw std::runtime_error("second order: missing targets");
        if (!v.scene || !v.deferred)
            throw std::runtime_error("second order: view lacks scene or deferred data");
        if (!scene || scene->extent().width != in.extent.width || scene->extent().height != in.extent.height)
        {
            scene = std::make_unique<Target>(physical, device, kScene, in.extent.width, in.extent.height);
            mask = std::make_unique<Target>(physical, device, kMask, in.extent.width, in.extent.height);
        }

        if ((drawForward && (!in.level || !in.levelTextures)) ||
            (b && b->transparentCount && (!in.level || !in.levelTextures || !in.frameImages)) ||
            (b && b->particleCount && !in.frameImages))
            throw std::runtime_error("second order: missing resources");

        if (b)
        {
            if (b->transparentCount)
                transparent.prepare(*in.frame, in.view, *in.level, *in.frameImages, *in.levelTextures, in.cubes,
                    in.environment, in.extent);
            if (b->particleCount)
            {
                std::vector<uint32_t> states(b->particleCount);
                for (uint32_t i = 0; i < b->particleCount; ++i)
                    states[i] = b->particles[i].state;
                particles.prepare(*b, *in.frameImages, in.frame->imageCount, in.position, v.scene->vp, states,
                    b->hudViewProjection, in.extent);
            }
        }
        const auto transparentItem = [&](const vk_frame::PassItem& item) { transparent.draw(command, item); };
        const auto list = [&](Particles::Stage stage) {
            // Without particles there is nothing to prepare them with; the
            // lists then hold transparent items only.
            if (b->particleCount)
                particles.record(command, stage, transparentItem);
            else
                transparent.record(command,
                    stage == Particles::Stage::Scene ? Transparent::Stage::Scene : Transparent::Stage::Mask);
        };

        const auto forwardStep = [&] {
            if (!drawForward)
                return;
            // Water samples the scene as it was before any second-order draw.
            scene->transition(command, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            copy(command, in.scene, scene->image(), in.extent);
            scene->transition(command, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, kReadLayout);
            ForwardInputs inputs;
            inputs.forward = f;
            inputs.level = in.level;
            inputs.levelTextures = in.levelTextures;
            inputs.frameImages = in.frameImages;
            inputs.view = v.deferred->view;
            inputs.projection = v.deferred->projection;
            inputs.atmosphere = v.scene->atmosphere;
            inputs.time = v.deferred->weatherTime;
            inputs.rain = v.deferred->rain;
            inputs.skyBlend = v.deferred->environment[3];
            inputs.position = in.position;
            inputs.accum = in.accum;
            inputs.scene = scene->sampledView();
            inputs.sky[0] = in.sky[0];
            inputs.sky[1] = in.sky[1];
            barrier(command);
            forward.record(command, inputs, {in.sceneView, kScene, in.extent}, {in.depth, kDepth, in.extent});
        };
        const auto sceneStep = [&] {
            if (!drawScene)
                return;
            barrier(command);
            begin(command, in.sceneView, in.depth, in.extent);
            list(Particles::Stage::Scene);
            vkCmdEndRendering(command);
        };
        if (in.blendedFirst)
        {
            sceneStep();
            forwardStep();
        }
        else
        {
            forwardStep();
            sceneStep();
        }

        if (!drawDistort)
            return;
        barrier(command);
        mask->transition(command, VK_IMAGE_LAYOUT_UNDEFINED, kColorLayout);
        VkClearValue clear{};
        clear.color = {{127.f / 255.f, 127.f / 255.f, 0.f, 127.f / 255.f}};
        begin(command, mask->view(), in.depth, in.extent, &clear);
        list(Particles::Stage::Mask);
        vkCmdEndRendering(command);
        mask->transition(command, kColorLayout, kReadLayout);
        barrier(command, in.scene, kColorLayout, kReadLayout);
        scene->transition(command, VK_IMAGE_LAYOUT_UNDEFINED, kColorLayout);
        distortion.prepare(mask->sampledView(), in.position, in.sceneView, in.extent);
        begin(command, scene->view(), VK_NULL_HANDLE, in.extent);
        distortion.record(command);
        vkCmdEndRendering(command);
        barrier(command, in.scene, kReadLayout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        scene->transition(command, kColorLayout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkImageCopy region{};
        region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.extent = {in.extent.width, in.extent.height, 1};
        vkCmdCopyImage(command, scene->image(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, in.scene,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        barrier(command, in.scene, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, kColorLayout);
    }
};

SecondOrder::SecondOrder(VkPhysicalDevice physical, VkDevice device, float mipBias)
    : state_(std::make_unique<State>(physical, device, mipBias))
{
}
SecondOrder::~SecondOrder() = default;
void SecondOrder::record(VkCommandBuffer command, const SecondOrderInputs& inputs)
{
    state_->record(command, inputs);
}
}
