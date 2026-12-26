// First-person equipment pass (see equipment.h). The equipment draws travel
// through DeferredModels as its hands stream, with their own id space.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "equipment.h"
#include "submit_check.h"

#include "buffers.h"
#include "deferred_model_assets.h"
#include "deferred_models.h"
#include "equipment_plan.h"
#include "vk_deferred_packet.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace gamevk
{
struct EquipmentPass::State
{
    State(VkPhysicalDevice physical, VkDevice device, VkSampler sampler, const EquipmentStyle& style)
        : style(style), assets(physical, device, nullptr, true),
          models(physical, device, nullptr, sampler,
              {style.idBase, style.cull, VK_FRONT_FACE_CLOCKWISE, style.depth, style.hudFlatDefGloss}),
          vertices(device), indices(device), palettes(device)
    {
        vkGetPhysicalDeviceMemoryProperties(physical, &memory);
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physical, &properties);
        alignment = std::max<VkDeviceSize>(16, properties.limits.minUniformBufferOffsetAlignment);
    }

    EquipmentStyle style;
    DeferredModelAssets assets;
    DeferredModels models;
    MappedBuffer vertices, indices, palettes;
    VkPhysicalDeviceMemoryProperties memory{};
    VkDeviceSize alignment = 16;
    uint64_t serial = 0;
};

EquipmentPass::EquipmentPass(
    VkPhysicalDevice physical, VkDevice device, VkSampler sampler, const EquipmentStyle& style)
    : state_(std::make_unique<State>(physical, device, sampler, style))
{
}

EquipmentPass::~EquipmentPass() = default;

uint32_t EquipmentPass::record(VkCommandBuffer command, const EquipmentInputs& in, const Target& id,
    const Target& albedo, const Target& position, const Target& depth)
{
    State& s = *state_;
    if (!in.equipment || !in.handsProjection || !in.view)
        throw std::runtime_error("equipment pass: missing inputs");
    const vk_frame::Equipment& e = *in.equipment;
    if (!e.count)
        return 0;

    const equipment_plan::Plan plan = equipment_plan::plan(e.draws, e.count, s.alignment);
    s.vertices.ensure(s.memory, plan.vbBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    s.indices.ensure(s.memory, plan.ibBytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    s.palettes.ensure(s.memory, plan.paletteBytes, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    std::vector<DeferredModels::Mesh> rows;
    for (uint32_t i = 0; i < e.count; ++i)
    {
        const vk_game::SkinDraw& d = e.draws[i];
        const equipment_plan::Row& row = plan.rows[i];
        std::memcpy(s.vertices.mapped + row.vb, d.vertices, size_t{d.vertexCount} * sizeof(level_skin::Vertex));
        std::memcpy(s.indices.mapped + row.ib, d.indices, size_t{d.indexCount} * sizeof(uint16_t));
        equipment_plan::fillPalette(s.palettes.mapped + row.palette, d);
        rows.push_back({row.vb, row.ib, row.palette});
    }
    s.vertices.flush();
    s.indices.flush();
    s.palettes.flush();

    vk_game::FlatScene scene{};
    scene.generation = in.generation;
    scene.vp = in.handsProjection;
    scene.capturePlay = 0; // rehash texels and replicas
    scene.hands = e.draws;
    scene.handCount = e.count;
    scene.handsProjection = in.handsProjection;
    vk_game::DeferredPacket packet{};
    packet.generation = in.generation;
    std::memcpy(packet.view, in.view, sizeof(packet.view));
    packet.hands = e.bindings;
    packet.handCount = e.count;
    packet.modelImages = in.images;
    packet.modelImageCount = in.imageCount;
    // Frame::images also holds what the other users of the frame refer to; the
    // model assets reject an image no binding names, so keep only the named.
    submit::Compact named;
    named.build(packet);

    vkwsi::Frame frame{};
    frame.cmd = command;
    frame.extent = id.extent();
    frame.serial = ++s.serial;
    s.assets.prepare(frame, scene, named.packet);
    const DeferredModels::Stream streams[3]{
        {}, {}, {s.vertices.buffer, s.indices.buffer, s.palettes.buffer, rows.data(), e.count}};
    s.models.prepare(frame, scene, named.packet, s.assets, streams);

    VkRenderingAttachmentInfo colors[3]{};
    const Target* targets[3]{&id, &albedo, &position};
    for (uint32_t i = 0; i < 3; ++i)
    {
        colors[i] = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        colors[i].imageView = targets[i]->view();
        colors[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        colors[i].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        colors[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    }
    VkRenderingAttachmentInfo depthInfo = colors[0];
    depthInfo.imageView = depth.view();
    depthInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea.extent = id.extent();
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 3;
    rendering.pColorAttachments = colors;
    rendering.pDepthAttachment = &depthInfo;
    vkCmdBeginRendering(command, &rendering);
    const float w = static_cast<float>(id.extent().width), h = static_cast<float>(id.extent().height);
    const VkViewport viewport{0.f, h, w, -h, 0.f, s.style.maxDepth};
    vkCmdSetViewport(command, 0, 1, &viewport);
    vkCmdSetScissor(command, 0, 1, &rendering.renderArea);
    for (uint32_t stream = 0; stream < 3; ++stream)
        s.models.record(frame, stream);
    vkCmdEndRendering(command);
    return static_cast<uint32_t>(rows.size());
}
}
