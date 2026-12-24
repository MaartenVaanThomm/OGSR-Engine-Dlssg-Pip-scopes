// deferred_lighting.cpp — N7 M1 deferred-lighting pass implementation.
//
// Author: GLM 5.3 Flash (Z.AI, T3 Code), 14 December 2026.
// AI-Model: GLM 5.3 Flash (glm-5.3-flash, z.ai).
// N71LightJoint revision by Gemini 4 Hydrogen (Medium) (gemini-4-hydrogen,
// Google Antigravity in T3 Code), 15 December 2026: 2*Ui::slotCount UBO pool
// size (accumSet + resolveSet per slot) and VK_ATTACHMENT_LOAD_OP_DONT_CARE
// for both full-overwrite PSDisplay passes while keeping LOAD for Accum/Scene.
// N71Preflight revision by GLM 5.3 Flash (glm-5.3-flash, Z.AI, T3 Code),
// 15 December 2026: one internal rebuildLighting() helper reconstructs the
// packet's light stream and direct terms (applying the frozen packet guards
// exactly once per invocation) for record(), and the new CPU-only
// DeferredLighting::validate() calls the same guards with the record() fog
// checks before acquire. Same credits as deferred_lighting.h: briefs by
// GPT-6.3 Astra (Codex);
// frozen deferred HLSL by Muse Spark 1.3 (T3 Code harness); SPIR-V generation
// by compile_deferred.py (GLM-5.3-flash (T3 Code), worker N71Shaders) after
// the N7 shader-reuse experiment in docs/renderer/vulkan/N7.md; LightTargets,
// vkwsi, ABI 12 packet, flat UI and buffer helper credits as listed there.
//
// DX12 provenance: shape checks, validation order, 288-byte constants fill,
// 64 KiB raw light-word table, frozen binding set, environment cube rules,
// linear-clamp mip-0 sampler, pipeline states and the exact
// Accum -> Resolve -> Display draw order mirror the DX12 DeferredPass in
// ogsr_engine/Layers/xrRenderDX10/r5_native_deferred.h (Muse Spark 1.3 (T3
// Code harness), DX12 M1 baseline fcef15e26, read via git show only).
// Vulkan register mapping follows the pinned deferred reflection in
// compile_deferred.py: constant buffers keep bindings 0..3, shifted textures
// and the raw light-row storage buffer start at binding 4 (t0 -> 4 ... t5 -> 9,
// t6/t7 -> 10/11), samplers start at 16 (s0 -> 16). Entry-point names are the
// real DXC names (deferredVSMain carries "VSMain"; the pixel stages carry
// "PSAccum"/"PSResolve"/"PSDisplay") — DXC never emits "main" here.
//
// Vulkan 1.3 core only (synchronization2 barriers, dynamic rendering);
// CPU-recorded work only: the class records on the caller's frame.cmd and
// never submits, waits, reads back or owns queue objects. Per-slot state is
// exactly the Ui::slotCount separately fenced slots: two host-visible buffers
// (288-byte constants mirror, 64 KiB raw light rows, flushed after fill) and
// three descriptor sets updated only for the slot being recorded.

#include "deferred_lighting.h"

#include "buffers.h"
#include "game_deferred_spv.h"
#include "level_deferred_shader.h"
#include "n7_spv.h"
#include "ui.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace gamevk
{
namespace
{
// Light plane float format (position, accum, scene; albedo is RGBA8 and is
// only ever sampled here). The clean capture target is RGBA8 UNORM.
constexpr VkFormat kFloatFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkFormat kCleanColorFormat = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkImageSubresourceRange kColorRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};

// Frozen b0 mirror size and the 64 KiB raw light-word table (1024 rows of 64
// bytes, the level_lighting::Light layout bit-copied).
// Binding numbers of the height-fog resolve: b0, t0..t3, t6, t7, s0.
constexpr uint32_t kFogBindings[]{0, 16, 17, 18, 19, 22, 23, 48};
constexpr uint32_t kSkyBinding = 20; // t4: the sky and clouds behind the pixel
constexpr VkDeviceSize kConstantsBytes = static_cast<VkDeviceSize>(sizeof(level_deferred::Constants));
constexpr uint32_t kMaxLights = 1024;
constexpr VkDeviceSize kLightsBytes =
    static_cast<VkDeviceSize>(kMaxLights) * static_cast<VkDeviceSize>(sizeof(level_lighting::Light));

[[noreturn]] void fail(const char* message)
{
    throw std::runtime_error(message);
}

void check(bool ok, const char* message)
{
    if (!ok)
        fail(message);
}

// One internal reconstruction of the packet's light stream and direct
// terms, shared verbatim by record() and the CPU-only
// DeferredLighting::validate(): the frozen packet guards run here exactly
// once per invocation, before any slot state or buffer mutates. An empty
// light stream is legal: the lights range is never formed over a null
// pointer, so no pointer arithmetic touches packet.lights when
// lightCount is zero.
struct RebuiltLighting
{
    level_lighting::Stream stream{};
    level_lighting::Direct direct{};
};

RebuiltLighting rebuildLighting(const vk_game::DeferredPacket& packet)
{
    check(packet.generation != 0, "Vulkan DeferredLighting zero packet generation");
    check(packet.lightCount <= kMaxLights,
        "Vulkan DeferredLighting light count exceeds the 1024-row storage buffer");
    check(packet.lightCount == 0 || packet.lights != nullptr,
        "Vulkan DeferredLighting missing light rows");
    check(packet.directActive, "Vulkan DeferredLighting direct terms inactive");
    RebuiltLighting rebuilt;
    rebuilt.direct.active = packet.directActive;
    static_assert(sizeof(rebuilt.direct.response) == sizeof(packet.directResponse),
        "Direct::response must mirror the packet words");
    static_assert(sizeof(rebuilt.direct.sun) == sizeof(packet.directSun),
        "Direct::sun must mirror the packet words");
    std::memcpy(rebuilt.direct.response, packet.directResponse, sizeof(rebuilt.direct.response));
    std::memcpy(rebuilt.direct.sun, packet.directSun, sizeof(rebuilt.direct.sun));
    check(level_lighting::validateDirect(rebuilt.direct),
        "Vulkan DeferredLighting invalid direct terms");
    // Rebuild the supplied stream words; constants below come from
    // level_deferred::constants on that stream.
    rebuilt.stream.active = true;
    rebuilt.stream.generation = packet.generation;
    std::memcpy(rebuilt.stream.view, packet.view, sizeof(rebuilt.stream.view));
    std::memcpy(rebuilt.stream.projection, packet.projection, sizeof(rebuilt.stream.projection));
    std::memcpy(rebuilt.stream.ambient, packet.ambient, sizeof(rebuilt.stream.ambient));
    std::memcpy(rebuilt.stream.environment, packet.environment, sizeof(rebuilt.stream.environment));
    std::memcpy(rebuilt.stream.sunColor, packet.sunColor, sizeof(rebuilt.stream.sunColor));
    std::memcpy(rebuilt.stream.sunDirection, packet.sunDirection, sizeof(rebuilt.stream.sunDirection));
    std::memcpy(rebuilt.stream.fog, packet.fog, sizeof(rebuilt.stream.fog));
    rebuilt.stream.rain = packet.rain;
    rebuilt.stream.wetness = packet.wetness;
    rebuilt.stream.fogDensity = packet.fogDensity;
    rebuilt.stream.sunActive = packet.sunActive;
    if (packet.lightCount > 0)
        rebuilt.stream.lights.assign(packet.lights, packet.lights + packet.lightCount);
    check(level_lighting::validate(rebuilt.stream),
        "Vulkan DeferredLighting invalid lighting stream");
    return rebuilt;
}

// One static shader module plus its stage description. The four deferred
// modules are consumed exactly as generated; no runtime compilation, no
// fallback. Entry names are the real DXC names, never "main".
template <size_t N>
VkPipelineShaderStageCreateInfo shaderStage(VkDevice device, VkShaderModule& module,
    VkShaderStageFlagBits stageBit, const uint32_t (&words)[N], const char* entry)
{
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = sizeof(words);
    ci.pCode = words;
    require(vkCreateShaderModule(device, &ci, nullptr, &module), "create deferred lighting shader module");
    VkPipelineShaderStageCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    info.stage = stageBit;
    info.module = module;
    info.pName = entry;
    return info;
}

// One single-target fullscreen-triangle pipeline: no vertex input, triangle
// list, full viewport/scissor as dynamic state (the caller's negative-height
// convention is set per scope at draw time), cull none, depth and stencil
// disabled, no blending, one colour attachment of the given format.
VkPipeline makePipeline(VkDevice device, VkFormat colorFormat, VkPipelineLayout layout,
    const VkPipelineShaderStageCreateInfo (&stages)[2])
{
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = VK_FALSE;
    ds.depthWriteEnable = VK_FALSE;
    ds.stencilTestEnable = VK_FALSE;
    VkPipelineColorBlendAttachmentState blend{};
    blend.blendEnable = VK_FALSE;
    blend.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    blend.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
    blend.colorBlendOp = VK_BLEND_OP_ADD;
    blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    blend.alphaBlendOp = VK_BLEND_OP_ADD;
    blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 1;
    cb.pAttachments = &blend;
    const VkDynamicState dynamicStates[]{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dyn.dynamicStateCount = 2;
    dyn.pDynamicStates = dynamicStates;
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &colorFormat;
    VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rendering};
    ci.stageCount = 2;
    ci.pStages = stages;
    ci.pVertexInputState = &vi;
    ci.pInputAssemblyState = &ia;
    ci.pViewportState = &viewport;
    ci.pRasterizationState = &rs;
    ci.pMultisampleState = &ms;
    ci.pDepthStencilState = &ds;
    ci.pColorBlendState = &cb;
    ci.pDynamicState = &dyn;
    ci.layout = layout;
    VkPipeline pipeline = VK_NULL_HANDLE;
    require(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &pipeline),
        "create deferred lighting pipeline");
    return pipeline;
}

// One fullscreen scope over a single colour attachment: load (no clears, the
// DX12 twin never clears), store, the full negative-height viewport that
// matches the DX12 path, full scissor, bind, draw. All layout work happens in
// the caller's tracked barriers outside rendering scopes.
void renderFullscreen(VkCommandBuffer cmd, VkImageView attachment, VkExtent2D extent,
    VkPipeline pipeline, VkPipelineLayout layout, VkDescriptorSet set,
    VkAttachmentLoadOp loadOp)
{
    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = attachment;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = loadOp;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea.extent = extent;
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &color;
    vkCmdBeginRendering(cmd, &rendering);
    const float height = static_cast<float>(extent.height);
    const VkViewport viewport{0.0f, height, static_cast<float>(extent.width), -height, 0.0f, 1.0f};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    const VkRect2D scissor{{0, 0}, extent};
    vkCmdSetScissor(cmd, 0, 1, &scissor);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    vkCmdEndRendering(cmd);
}
} // namespace

struct DeferredLighting::State
{
    // Per retired frame slot: the only mutable resources of this class. The
    // caller fences the slot before record() touches it, so the buffer fills
    // and descriptor updates below never race an in-flight submission.
    struct Slot
    {
        explicit Slot(VkDevice owner)
            : constants(owner), lights(owner)
        {
        }

        MappedBuffer constants; // 288-byte level_deferred::Constants mirror
        MappedBuffer lights; // 64 KiB raw light rows, zero-filled dummy at 0
        VkDescriptorSet accumSet = VK_NULL_HANDLE;
        VkDescriptorSet resolveSet = VK_NULL_HANDLE;
        VkDescriptorSet fogSet = VK_NULL_HANDLE;
        VkDescriptorSet displaySet = VK_NULL_HANDLE;
        uint64_t lastSerial = 0;
        bool used = false;
    };

    template <size_t... I>
    static std::array<Slot, Ui::slotCount> makeSlots(VkDevice device, std::index_sequence<I...>)
    {
        return std::array<Slot, Ui::slotCount>{(static_cast<void>(I), Slot{device})...};
    }

    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties memoryProperties{};
    vk_game::Log log = nullptr;
    std::array<Slot, Ui::slotCount> slots;

    // Static resources shared by every record.
    VkDescriptorSetLayout accumSetLayout = VK_NULL_HANDLE;
    VkDescriptorSetLayout resolveSetLayout = VK_NULL_HANDLE;
    VkDescriptorSetLayout fogSetLayout = VK_NULL_HANDLE;
    VkDescriptorSetLayout displaySetLayout = VK_NULL_HANDLE;
    VkPipelineLayout accumLayout = VK_NULL_HANDLE;
    VkPipelineLayout resolveLayout = VK_NULL_HANDLE;
    VkPipelineLayout fogLayout = VK_NULL_HANDLE;
    VkPipelineLayout displayLayout = VK_NULL_HANDLE;
    VkSampler environmentSampler = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkShaderModule vertexModule = VK_NULL_HANDLE;
    VkShaderModule psAccumModule = VK_NULL_HANDLE;
    VkShaderModule psResolveModule = VK_NULL_HANDLE;
    VkShaderModule psFogModule = VK_NULL_HANDLE;
    VkShaderModule psDisplayModule = VK_NULL_HANDLE;
    VkPipeline accumPipeline = VK_NULL_HANDLE;
    VkPipeline resolvePipeline = VK_NULL_HANDLE;
    VkPipeline fogPipeline = VK_NULL_HANDLE;
    std::unordered_map<VkFormat, VkPipeline> displayPipelines;

    State(VkPhysicalDevice phys, VkDevice dev, vk_game::Log callback)
        : physical(phys), device(dev), log(callback),
        slots(makeSlots(dev, std::make_index_sequence<Ui::slotCount>()))
    {
        // Null handles are rejected before any Vulkan call is made with them.
        check(dev != VK_NULL_HANDLE, "Vulkan DeferredLighting requires a valid device");
        check(phys != VK_NULL_HANDLE, "Vulkan DeferredLighting requires a valid physical device");
        vkGetPhysicalDeviceMemoryProperties(physical, &memoryProperties);
        try
        {
            createStatic();
        }
        catch (...)
        {
            // Partial construction releases every handle created so far.
            destroyAll();
            throw;
        }
    }

    ~State()
    {
        // Caller contract: the device is idle for this instance when the last
        // reference dies (same retirement discipline as LightTargets).
        destroyAll();
    }

    void destroyAll() noexcept
    {
        for (const auto& entry : displayPipelines)
            vkDestroyPipeline(device, entry.second, nullptr);
        displayPipelines.clear();
        if (accumPipeline)
            vkDestroyPipeline(device, accumPipeline, nullptr);
        if (fogPipeline)
            vkDestroyPipeline(device, fogPipeline, nullptr);
        fogPipeline = VK_NULL_HANDLE;
        if (resolvePipeline)
            vkDestroyPipeline(device, resolvePipeline, nullptr);
        accumPipeline = VK_NULL_HANDLE;
        resolvePipeline = VK_NULL_HANDLE;
        if (vertexModule)
            vkDestroyShaderModule(device, vertexModule, nullptr);
        if (psAccumModule)
            vkDestroyShaderModule(device, psAccumModule, nullptr);
        if (psFogModule)
            vkDestroyShaderModule(device, psFogModule, nullptr);
        psFogModule = VK_NULL_HANDLE;
        if (psResolveModule)
            vkDestroyShaderModule(device, psResolveModule, nullptr);
        if (psDisplayModule)
            vkDestroyShaderModule(device, psDisplayModule, nullptr);
        vertexModule = VK_NULL_HANDLE;
        psAccumModule = VK_NULL_HANDLE;
        psResolveModule = VK_NULL_HANDLE;
        psDisplayModule = VK_NULL_HANDLE;
        if (pool)
            vkDestroyDescriptorPool(device, pool, nullptr);
        pool = VK_NULL_HANDLE;
        if (environmentSampler)
            vkDestroySampler(device, environmentSampler, nullptr);
        environmentSampler = VK_NULL_HANDLE;
        if (accumLayout)
            vkDestroyPipelineLayout(device, accumLayout, nullptr);
        if (fogLayout)
            vkDestroyPipelineLayout(device, fogLayout, nullptr);
        fogLayout = VK_NULL_HANDLE;
        if (resolveLayout)
            vkDestroyPipelineLayout(device, resolveLayout, nullptr);
        if (displayLayout)
            vkDestroyPipelineLayout(device, displayLayout, nullptr);
        accumLayout = VK_NULL_HANDLE;
        resolveLayout = VK_NULL_HANDLE;
        displayLayout = VK_NULL_HANDLE;
        if (accumSetLayout)
            vkDestroyDescriptorSetLayout(device, accumSetLayout, nullptr);
        if (fogSetLayout)
            vkDestroyDescriptorSetLayout(device, fogSetLayout, nullptr);
        fogSetLayout = VK_NULL_HANDLE;
        if (resolveSetLayout)
            vkDestroyDescriptorSetLayout(device, resolveSetLayout, nullptr);
        if (displaySetLayout)
            vkDestroyDescriptorSetLayout(device, displaySetLayout, nullptr);
        accumSetLayout = VK_NULL_HANDLE;
        resolveSetLayout = VK_NULL_HANDLE;
        displaySetLayout = VK_NULL_HANDLE;
        for (auto& slot : slots)
        {
            slot.constants.clear();
            slot.lights.clear();
            slot.accumSet = VK_NULL_HANDLE;
            slot.resolveSet = VK_NULL_HANDLE;
            slot.fogSet = VK_NULL_HANDLE;
            slot.displaySet = VK_NULL_HANDLE;
            slot.lastSerial = 0;
            slot.used = false;
        }
    }

    void createStatic()
    {
        // Accum pass: b0 constants, id (R32_UINT), albedoGloss, positionData
        // and the raw light rows at storage binding 9, all fragment stage
        // (the pinned deferred reflection has no vertex-stage descriptors).
        VkDescriptorSetLayoutBinding accumBindings[]{
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {4, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {5, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {6, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {9, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        };
        accumSetLayout = makeSetLayout(accumBindings);
        // Resolve pass: b0 constants, id, albedo, position, accum, the two
        // required environment cubes and the linear-clamp mip-0 sampler.
        VkDescriptorSetLayoutBinding resolveBindings[]{
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {4, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {5, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {6, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {7, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {10, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {11, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {16, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        };
        resolveSetLayout = makeSetLayout(resolveBindings);
        // The submitFrame route resolves with R4's height fog: the pinned N7
        // PSResolve, whose reflection shifts textures to 16.. and s0 to 48.
        VkDescriptorSetLayoutBinding fogBindings[std::size(resolveBindings) + 1];
        for (size_t i = 0; i < std::size(resolveBindings); ++i)
        {
            fogBindings[i] = resolveBindings[i];
            fogBindings[i].binding = kFogBindings[i];
        }
        fogBindings[std::size(resolveBindings)] = {
            kSkyBinding, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        fogSetLayout = makeSetLayout(fogBindings);
        // Display pass: the sampled Scene plane only.
        VkDescriptorSetLayoutBinding displayBindings[]{
            {8, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        };
        displaySetLayout = makeSetLayout(displayBindings);

        accumLayout = makeLayout(accumSetLayout);
        resolveLayout = makeLayout(resolveSetLayout);
        fogLayout = makeLayout(fogSetLayout);
        displayLayout = makeLayout(displaySetLayout);

        // Static environment sampler, the DX12 twin's s0: linear filter,
        // clamp in every axis, mip 0 pinned (MaxLOD 0), no anisotropy, no
        // comparison, transparent-black border.
        VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sampler.magFilter = VK_FILTER_LINEAR;
        sampler.minFilter = VK_FILTER_LINEAR;
        sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler.mipLodBias = 0.0f;
        sampler.maxAnisotropy = 1.0f;
        sampler.compareOp = VK_COMPARE_OP_NEVER;
        sampler.minLod = 0.0f;
        sampler.maxLod = 0.0f;
        sampler.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
        require(vkCreateSampler(device, &sampler, nullptr, &environmentSampler),
            "create deferred lighting environment sampler");

        // Per-slot sets: three per slot, allocated once, updated per record.
        std::array<VkDescriptorSetLayout, 4u * Ui::slotCount> setLayouts{};
        for (uint32_t slot = 0; slot < Ui::slotCount; ++slot)
        {
            setLayouts[4u * slot + 0u] = accumSetLayout;
            setLayouts[4u * slot + 1u] = resolveSetLayout;
            setLayouts[4u * slot + 2u] = displaySetLayout;
            setLayouts[4u * slot + 3u] = fogSetLayout;
        }
        std::array<VkDescriptorPoolSize, 4> poolSizes{
            VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 3u * Ui::slotCount},
            VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 17u * Ui::slotCount},
            VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, Ui::slotCount},
            VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_SAMPLER, 2u * Ui::slotCount},
        };
        VkDescriptorPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        poolInfo.maxSets = 4u * Ui::slotCount;
        poolInfo.poolSizeCount = static_cast<uint32_t>(poolSizes.size());
        poolInfo.pPoolSizes = poolSizes.data();
        require(vkCreateDescriptorPool(device, &poolInfo, nullptr, &pool),
            "create deferred lighting descriptor pool");
        VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocate.descriptorPool = pool;
        allocate.descriptorSetCount = static_cast<uint32_t>(setLayouts.size());
        allocate.pSetLayouts = setLayouts.data();
        std::array<VkDescriptorSet, 4u * Ui::slotCount> sets{};
        require(vkAllocateDescriptorSets(device, &allocate, sets.data()),
            "allocate deferred lighting descriptor sets");
        for (uint32_t slot = 0; slot < Ui::slotCount; ++slot)
        {
            slots[slot].accumSet = sets[4u * slot + 0u];
            slots[slot].resolveSet = sets[4u * slot + 1u];
            slots[slot].displaySet = sets[4u * slot + 2u];
            slots[slot].fogSet = sets[4u * slot + 3u];
        }

        // Static shader modules from the generated SPIR-V, then the two
        // RGBA16F pipelines. Display pipelines are per format and lazily
        // built in record() from the cached stage pair below.
        const VkPipelineShaderStageCreateInfo vertexStage =
            shaderStage(device, vertexModule, VK_SHADER_STAGE_VERTEX_BIT,
                deferred_spv::deferredVSMain, "VSMain");
        const VkPipelineShaderStageCreateInfo psAccumStage =
            shaderStage(device, psAccumModule, VK_SHADER_STAGE_FRAGMENT_BIT,
                deferred_spv::deferredPSAccum, "PSAccum");
        const VkPipelineShaderStageCreateInfo psResolveStage =
            shaderStage(device, psResolveModule, VK_SHADER_STAGE_FRAGMENT_BIT,
                deferred_spv::deferredPSResolve, "PSResolve");
        const VkPipelineShaderStageCreateInfo psDisplayStage =
            shaderStage(device, psDisplayModule, VK_SHADER_STAGE_FRAGMENT_BIT,
                deferred_spv::deferredPSDisplay, "PSDisplay");
        VkPipelineShaderStageCreateInfo accumStages[]{vertexStage, psAccumStage};
        accumPipeline = makePipeline(device, kFloatFormat, accumLayout, accumStages);
        VkPipelineShaderStageCreateInfo resolveStages[]{vertexStage, psResolveStage};
        resolvePipeline = makePipeline(device, kFloatFormat, resolveLayout, resolveStages);
        VkPipelineShaderStageCreateInfo fogStages[]{vertexStage,
            shaderStage(device, psFogModule, VK_SHADER_STAGE_FRAGMENT_BIT, n7_spv::deferred_skyblend_PSResolve, "PSResolve")};
        fogPipeline = makePipeline(device, kFloatFormat, fogLayout, fogStages);
        displayVertexStage = vertexStage;
        displayFragmentStage = psDisplayStage;
    }

    VkDescriptorSetLayout makeSetLayout(const VkDescriptorSetLayoutBinding* bindings, uint32_t count)
    {
        VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        info.bindingCount = count;
        info.pBindings = bindings;
        VkDescriptorSetLayout layout = VK_NULL_HANDLE;
        require(vkCreateDescriptorSetLayout(device, &info, nullptr, &layout),
            "create deferred lighting descriptor set layout");
        return layout;
    }

    template <size_t N>
    VkDescriptorSetLayout makeSetLayout(const VkDescriptorSetLayoutBinding (&bindings)[N])
    {
        return makeSetLayout(bindings, static_cast<uint32_t>(N));
    }

    VkPipelineLayout makeLayout(VkDescriptorSetLayout setLayout)
    {
        VkPipelineLayoutCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        info.setLayoutCount = 1;
        info.pSetLayouts = &setLayout;
        VkPipelineLayout layout = VK_NULL_HANDLE;
        require(vkCreatePipelineLayout(device, &info, nullptr, &layout),
            "create deferred lighting pipeline layout");
        return layout;
    }

    // Format-specific PSDisplay pipelines (RGBA8_UNORM clean target, RGBA8 or
    // BGRA8 UNORM presentation view), cached per format like the world pass.
    VkPipeline displayPipeline(VkFormat format)
    {
        check(format == VK_FORMAT_R8G8B8A8_UNORM || format == VK_FORMAT_B8G8R8A8_UNORM,
            "Vulkan DeferredLighting unsupported display format");
        const auto found = displayPipelines.find(format);
        if (found != displayPipelines.end())
            return found->second;
        VkPipelineShaderStageCreateInfo stages[]{displayVertexStage, displayFragmentStage};
        VkPipeline pipeline = makePipeline(device, format, displayLayout, stages);
        displayPipelines.emplace(format, pipeline);
        return pipeline;
    }

    // One write of a sampled-image descriptor (separate from the sampler,
    // exactly as the pinned reflection binds them).
    static VkDescriptorImageInfo sampledImage(VkImageView view)
    {
        VkDescriptorImageInfo info{};
        info.sampler = VK_NULL_HANDLE;
        info.imageView = view;
        info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        return info;
    }

    void write(VkDescriptorSet set, uint32_t binding, VkDescriptorType type,
        const VkDescriptorImageInfo* image)
    {
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = set;
        write.dstBinding = binding;
        write.descriptorCount = 1;
        write.descriptorType = type;
        write.pImageInfo = image;
        vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
    }

    void write(VkDescriptorSet set, uint32_t binding, VkDescriptorType type,
        const VkDescriptorBufferInfo* buffer)
    {
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = set;
        write.dstBinding = binding;
        write.descriptorCount = 1;
        write.descriptorType = type;
        write.pBufferInfo = buffer;
        vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
    }

    void record(const vkwsi::Frame& frame, LightTargets& targets,
        const vk_game::DeferredPacket& packet, const level_view::Atmosphere& atmosphere,
        VkImageView idView, VkImageView environment0, VkImageView environment1,
        VkImageView cleanColor, VkImage accumulation, bool heightFog)
    {
        // ---- Validation: nothing mutates before every guard passes. ----
        const VkCommandBuffer cmd = frame.cmd;
        check(cmd != VK_NULL_HANDLE, "Vulkan DeferredLighting record without a command buffer");
        check(frame.slot < Ui::slotCount, "Vulkan DeferredLighting frame slot out of range");
        check(frame.view != VK_NULL_HANDLE, "Vulkan DeferredLighting presentation view missing");
        check(idView != VK_NULL_HANDLE, "Vulkan DeferredLighting id view missing");
        check(environment0 != VK_NULL_HANDLE, "Vulkan DeferredLighting environment 0 view missing");
        check(environment1 != VK_NULL_HANDLE, "Vulkan DeferredLighting environment 1 view missing");
        check(cleanColor != VK_NULL_HANDLE, "Vulkan DeferredLighting clean colour view missing");
        check(frame.format == VK_FORMAT_R8G8B8A8_UNORM || frame.format == VK_FORMAT_B8G8R8A8_UNORM,
            "Vulkan DeferredLighting unsupported presentation format");
        check(frame.slot == targets.slot(),
            "Vulkan DeferredLighting frame slot does not match the light targets");
        check(frame.serial == targets.serial(),
            "Vulkan DeferredLighting frame serial does not match the light targets epoch");
        check(frame.extent.width == targets.width() && frame.extent.height == targets.height(),
            "Vulkan DeferredLighting extent does not match the light targets");
        check(targets.width() != 0 && targets.height() != 0,
            "Vulkan DeferredLighting empty light targets extent");
        check(!targets.pending(),
            "Vulkan DeferredLighting light targets capture still pending drain");
        Slot& slot = slots[frame.slot];
        check(!slot.used || frame.serial > slot.lastSerial,
            "Vulkan DeferredLighting serial already consumed by this slot");
        // Atmosphere fog endpoints, the level_atmosphere rules of the DX12
        // twin: finite, fogNear >= 0, fogFar > fogNear (view-depth units).
        check(std::isfinite(atmosphere.fogNear) && atmosphere.fogNear >= 0.0f,
            "Vulkan DeferredLighting invalid fogNear");
        check(std::isfinite(atmosphere.fogFar) && atmosphere.fogFar > atmosphere.fogNear,
            "Vulkan DeferredLighting invalid fogFar");
        // Packet guards: the World prechecked it, but count, pointer, direct
        // activity and generation are re-verified here, never assumed. The
        // shared rebuild applies the frozen validators exactly once per
        // invocation (the same guards DeferredLighting::validate exposes
        // before acquire).
        const RebuiltLighting rebuilt = rebuildLighting(packet);
        const level_lighting::Direct& direct = rebuilt.direct;
        level_deferred::Constants constants =
            level_deferred::constants(rebuilt.stream, targets.width(), targets.height());
        // The final rows are written explicitly by this caller, exactly like
        // the DX12 twin: fog endpoints from the atmosphere, the direct
        // response and unscaled sun bit-copied.
        static_assert(offsetof(level_deferred::Constants, fogNear) == 240,
            "level_deferred::Constants::fogNear must sit at offset 240");
        static_assert(offsetof(level_deferred::Constants, response) == 256,
            "level_deferred::Constants::response must sit at offset 256");
        static_assert(offsetof(level_deferred::Constants, unscaledSun) == 272,
            "level_deferred::Constants::unscaledSun must sit at offset 272");
        static_assert(sizeof(constants.response) == sizeof(direct.response),
            "Direct::response must fill Constants::response exactly");
        static_assert(sizeof(constants.unscaledSun) == sizeof(direct.sun),
            "Direct::sun must fill Constants::unscaledSun exactly");
        constants.fogNear = atmosphere.fogNear;
        constants.fogFar = atmosphere.fogFar;
        constants.heightFog = heightFog ? 1u : 0u; // the frozen M1 shader ignores it
        // The submit route without a sun, local or emissive section lights
        // here: R4's raw colour for unshadowed point lights, as in LightStage.
        constants.pointRaw = heightFog ? 1u : 0u;
        constants.padFog1 = 0.0f;
        std::memcpy(constants.response, direct.response, sizeof(constants.response));
        std::memcpy(constants.unscaledSun, direct.sun, sizeof(constants.unscaledSun));

        // ---- Mutation starts here (validated slot, buffers, descriptors).
        slot.constants.ensure(memoryProperties, kConstantsBytes,
            VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        slot.lights.ensure(memoryProperties, kLightsBytes,
            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        std::memcpy(slot.constants.mapped, &constants, sizeof(constants));
        slot.constants.flush();
        // The raw light rows ride the frozen 64-byte layout; the whole table
        // is zero-filled every record so the bound range stays valid (and the
        // count 0 dummy is a real nonzero range over zeroed memory).
        std::memset(slot.lights.mapped, 0, static_cast<size_t>(kLightsBytes));
        const VkDeviceSize lightBytes =
            static_cast<VkDeviceSize>(packet.lightCount) * sizeof(level_lighting::Light);
        if (lightBytes > 0)
            std::memcpy(slot.lights.mapped, packet.lights, static_cast<size_t>(lightBytes));
        slot.lights.flush();

        const VkImageView albedoView = targets.view(LightTargets::Plane::Albedo);
        const VkImageView positionView = targets.view(LightTargets::Plane::Position);
        const VkImageView accumView = targets.view(LightTargets::Plane::Accum);
        const VkImageView sceneView = targets.view(LightTargets::Plane::Scene);

        const VkDescriptorBufferInfo constantsInfo{slot.constants.buffer, 0, kConstantsBytes};
        const VkDescriptorBufferInfo lightsInfo{slot.lights.buffer, 0, kLightsBytes};
        write(slot.accumSet, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &constantsInfo);
        write(slot.accumSet, 9, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &lightsInfo);
        const VkDescriptorImageInfo idInfo = sampledImage(idView);
        write(slot.accumSet, 4, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &idInfo);
        const VkDescriptorImageInfo albedoInfo = sampledImage(albedoView);
        write(slot.accumSet, 5, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &albedoInfo);
        const VkDescriptorImageInfo positionInfo = sampledImage(positionView);
        write(slot.accumSet, 6, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &positionInfo);

        write(slot.resolveSet, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &constantsInfo);
        write(slot.resolveSet, 4, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &idInfo);
        write(slot.resolveSet, 5, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &albedoInfo);
        write(slot.resolveSet, 6, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &positionInfo);
        const VkDescriptorImageInfo accumInfo = sampledImage(accumView);
        write(slot.resolveSet, 7, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &accumInfo);
        const VkDescriptorImageInfo env0Info = sampledImage(environment0);
        write(slot.resolveSet, 10, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &env0Info);
        const VkDescriptorImageInfo env1Info = sampledImage(environment1);
        write(slot.resolveSet, 11, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &env1Info);
        VkDescriptorImageInfo samplerInfo{};
        samplerInfo.sampler = environmentSampler;
        write(slot.resolveSet, 16, VK_DESCRIPTOR_TYPE_SAMPLER, &samplerInfo);

        if (heightFog)
        {
            const VkDescriptorImageInfo* images[]{&idInfo, &albedoInfo, &positionInfo, &accumInfo, &env0Info, &env1Info};
            write(slot.fogSet, kFogBindings[0], VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, &constantsInfo);
            for (size_t i = 0; i < std::size(images); ++i)
                write(slot.fogSet, kFogBindings[i + 1], VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, images[i]);
            write(slot.fogSet, kFogBindings[7], VK_DESCRIPTOR_TYPE_SAMPLER, &samplerInfo);
            const VkDescriptorImageInfo behindInfo = sampledImage(targets.copySceneBehind(cmd));
            write(slot.fogSet, kSkyBinding, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &behindInfo);
        }

        const VkDescriptorImageInfo sceneInfo = sampledImage(sceneView);
        write(slot.displaySet, 8, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &sceneInfo);

        // ---- Recording, exact DX12 draw order. ----
        const VkExtent2D extent{targets.width(), targets.height()};
        // PSAccum: the sampled weather scratch returns to its attachment
        // layout for the load, then accumulates into the RGBA16F Accum plane.
        // With the Sun section the accumulation was drawn by sun_stage.cpp.
        if (accumulation)
            targets.copyIntoAccum(cmd, accumulation);
        else
        {
            targets.toAttachment(cmd, LightTargets::Plane::Accum);
            renderFullscreen(cmd, accumView, extent, accumPipeline, accumLayout, slot.accumSet,
                VK_ATTACHMENT_LOAD_OP_LOAD);
            targets.toSampled(cmd, LightTargets::Plane::Accum);
        }
        // PSResolve: explicit Scene load ordering (the prepopulated sky must
        // survive the id-0 discards), resolve accum + both environment cubes.
        targets.toAttachment(cmd, LightTargets::Plane::Scene);
        renderFullscreen(cmd, sceneView, extent, heightFog ? fogPipeline : resolvePipeline,
            heightFog ? fogLayout : resolveLayout, heightFog ? slot.fogSet : slot.resolveSet,
            VK_ATTACHMENT_LOAD_OP_LOAD);
        targets.toSampled(cmd, LightTargets::Plane::Scene);
        // PSDisplay twice, presentation first then the clean capture target,
        // both full-overwrite stores over the now-sampled Scene plane.
        renderFullscreen(cmd, frame.view, extent, displayPipeline(frame.format),
            displayLayout, slot.displaySet, VK_ATTACHMENT_LOAD_OP_DONT_CARE);
        renderFullscreen(cmd, cleanColor, extent, displayPipeline(kCleanColorFormat),
            displayLayout, slot.displaySet, VK_ATTACHMENT_LOAD_OP_DONT_CARE);

        slot.lastSerial = frame.serial;
        slot.used = true;
        if (log)
        {
            log("R5VK deferred lighting recorded slot=%u serial=%llu lights=%u extent=%ux%u",
                frame.slot, static_cast<unsigned long long>(frame.serial), packet.lightCount,
                extent.width, extent.height);
        }
    }

    // Stages kept alive for the lazily created format-specific display
    // pipelines (the modules outlive every pipeline; destroyAll releases
    // pipelines before modules).
    VkPipelineShaderStageCreateInfo displayVertexStage{};
    VkPipelineShaderStageCreateInfo displayFragmentStage{};
};

DeferredLighting::DeferredLighting(VkPhysicalDevice physical, VkDevice device, vk_game::Log log)
    : state_(std::make_unique<State>(physical, device, log))
{
}

DeferredLighting::~DeferredLighting() = default;

void DeferredLighting::record(const vkwsi::Frame& frame, LightTargets& targets,
    const vk_game::DeferredPacket& packet, const level_view::Atmosphere& atmosphere,
    VkImageView idView, VkImageView environment0, VkImageView environment1,
    VkImageView cleanColor, VkImage accumulation, bool heightFog)
{
    state_->record(frame, targets, packet, atmosphere, idView, environment0,
        environment1, cleanColor, accumulation, heightFog);
}

void DeferredLighting::validate(const vk_game::DeferredPacket& packet,
    const level_view::Atmosphere& atmosphere)
{
    // CPU-only pre-acquire validation: the record() fog and packet guards
    // with no Vulkan call, no handles and no mutation. Throws
    // std::runtime_error with the exact record() messages on failure.
    check(std::isfinite(atmosphere.fogNear) && atmosphere.fogNear >= 0.0f,
        "Vulkan DeferredLighting invalid fogNear");
    check(std::isfinite(atmosphere.fogFar) && atmosphere.fogFar > atmosphere.fogNear,
        "Vulkan DeferredLighting invalid fogFar");
    rebuildLighting(packet);
}

} // namespace gamevk
