// deferred_surface.cpp — N7 M1 deferred GPU surface pass implementation.
//
// Author: GLM 5.3 Flash (Z.AI, T3 Code), 14 December 2026.
// AI-Model: GLM 5.3 Flash (glm-5.3-flash, z.ai).
// Integration correction (UV28 TEXCOORD0 byte 28, unused VB tag 0 ctor
// parity with draw-time rejection, tree/terrain hemisphere guard,
// prepare slot-state reset before mutation, record pre-checks, constexpr
// vertex-input layout assertions): Gemini 4 Hydrogen (Medium), 15 December 2026.
// Same credits as deferred_surface.h: coordination briefs by GPT-6.3 Astra
// (Codex); DX12 provenance from the deferred branch of r5_native_surface.h
// (DX12 M1 baseline fcef15e26, read via git show only); frozen HLSL by
// Muse Spark 1.3 (T3 Code harness); SPIR-V generation by compile_deferred.py
// (GLM-5.3-flash (T3 Code), worker N71Shaders) after the N7 shader-reuse
// experiment in docs/renderer/vulkan/N7.md (GPT-6.3 Astra (Codex)); ABI 12,
// vkwsi, flat UI, buffer helper, textures and portable contract credits as
// listed there.
//
// Vulkan register mapping follows the pinned deferred reflection in
// compile_deferred.py: the deferred compile shifts textures by 4 and
// samplers by 16 (-fvk-t-shift 4 0, -fvk-s-shift 16 0) and keeps constant
// buffers at bindings 0..3, so the surface draw consumes exactly: constants
// binding 0 (the 256-byte level_surface::DeferredConstants mirror, vertex
// and fragment visibility), textures t0..t11 at bindings 4..15, samplers
// 16 (Textures::sampler, the smp_base twin) and 17 (the linear clamp
// point-mip-0 smp_hemi twin). Entry-point names are the real DXC names
// (surfaceVSMain and surface28VSMain carry "VSMain", the tree stage carries
// "VSTree", the pixel stage "PSMain") — DXC never emits "main" here.
//
// The staged ABI 12 mirror resolves before the checkout includes on the
// MSVC include path; the generated SPIR-V header comes from the deferred
// shader yard. Vulkan 1.3 core only (dynamic rendering); CPU-recorded work
// only: the class records on the caller's frame.cmd and never submits,
// waits or owns queue objects. Per-slot state is exactly the Ui::slotCount
// separately fenced slots: the aligned dynamic-uniform host buffer, one
// descriptor pool with its per-draw sets (reset only for the fenced slot)
// and the prepared draw metadata.

#include "deferred_surface.h"

#include "n7_spv.h"
#include "buffers.h"
#include "game_deferred_spv.h"
#include "level_atmosphere.h"
#include "level_gloss.h"
#include "level_surface_shader.h"
#include "ui.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <utility>
#include <vector>
// Last on purpose: it includes windows.h, whose macros must not reach the headers above.
#include "../../../../ogsr_engine/Include/vk_frame_log.h"

namespace gamevk
{
namespace
{
// Deferred G-buffer formats the caller renders into: ID R32_UINT,
// albedoGloss RGBA8_UNORM, positionData RGBA16F, D32F depth — the exact
// DX12 deferred MRT plus depth.
constexpr VkFormat kIdFormat = VK_FORMAT_R32_UINT;
constexpr VkFormat kAlbedoFormat = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkFormat kPositionFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkFormat kDepthFormat = VK_FORMAT_D32_SFLOAT;

// The portable 32-byte static vertex layout and the 64-byte tree instance
// payload (16 floats, the level_view::TreeInstance rows).
constexpr uint32_t kGeometryStride = 32;
constexpr uint32_t kInstanceBytes = 64;
// The 256-byte level_surface::DeferredConstants row.
constexpr VkDeviceSize kConstantsBytes =
    static_cast<VkDeviceSize>(sizeof(level_surface::DeferredConstants));
// Bounded per-frame draw list: the UBO grows by aligned 256-byte rows and
// the descriptor pool by whole sets, so the pass stays inside documented
// host-visible and pool limits.
constexpr uint32_t kMaxDraws = 16384;
// The TEXCOORD0 byte offsets of the two static layouts.
constexpr uint32_t kUv24 = 24;
constexpr uint32_t kUv28 = 28;

static_assert(vk_game::version == 17, "DeferredSurface requires the staged ABI 17 headers");
static_assert(sizeof(level_surface::DeferredConstants) == kConstantsBytes,
    "DeferredConstants must stay 256 bytes");
static_assert(offsetof(level_surface::DeferredConstants, materialValue) == 88,
    "DeferredConstants::materialValue must sit at offset 88");
static_assert(offsetof(level_surface::DeferredConstants, hemiSource) == 92,
    "DeferredConstants::hemiSource must sit at offset 92");
static_assert(offsetof(level_surface::DeferredConstants, atmosphere) == 96,
    "DeferredConstants::atmosphere must sit at offset 96");
static_assert(offsetof(level_surface::DeferredConstants, view) == 176,
    "DeferredConstants::view must sit at offset 176");
static_assert(offsetof(level_surface::DeferredConstants, glossMode) == 240,
    "DeferredConstants::glossMode must sit at offset 240");
static_assert(offsetof(level_surface::DeferredConstants, wetness) == 252,
    "DeferredConstants::wetness must sit at offset 252");

[[noreturn]] void fail(const char* message)
{
    throw std::runtime_error(message);
}

void check(bool ok, const char* message)
{
    if (!ok)
        fail(message);
}

// Power-of-two round-up for dynamic uniform offsets, overflow-guarded.
VkDeviceSize alignUp(VkDeviceSize value, VkDeviceSize alignment)
{
    check(alignment != 0, "Vulkan DeferredSurface zero uniform offset alignment");
    const VkDeviceSize rounded = value + (alignment - 1);
    check(rounded >= value, "Vulkan DeferredSurface uniform offset arithmetic overflow");
    return rounded / alignment * alignment;
}

// One static shader module plus its stage description. The four surface
// modules are consumed exactly as generated; no runtime compilation, no
// fallback. Entry names are the real DXC names, never "main".
template <size_t N>
VkPipelineShaderStageCreateInfo shaderStage(VkDevice device, VkShaderModule& module,
    VkShaderStageFlagBits stageBit, const uint32_t (&words)[N], const char* entry)
{
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = sizeof(words);
    ci.pCode = words;
    require(vkCreateShaderModule(device, &ci, nullptr, &module),
        "create deferred surface shader module");
    VkPipelineShaderStageCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    info.stage = stageBit;
    info.module = module;
    info.pName = entry;
    return info;
}

// Vertex input for one surface pipeline, exactly the pinned reflection:
// Float3 position at 0, Color4x8 normal/tangent/binormal at 12/16/20,
// Short2 TEXCOORD0 at 24 + Short2 TEXCOORD1 at 28 for UV24 static,
// Short2 TEXCOORD0 at 28 (skipping packed color at 24) for UV28 static,
// Short4 TEXCOORD0 at 24 plus four per-instance float4 tree rows (16 floats,
// 64 bytes) for trees.
struct VertexInputState
{
    std::array<VkVertexInputBindingDescription, 2> bindings{};
    std::array<VkVertexInputAttributeDescription, 9> attributes{};
    uint32_t bindingCount = 0;
    uint32_t attributeCount = 0;
};

constexpr VertexInputState makeVertexInput(bool tree, bool hemiUv)
{
    VertexInputState state{};
    state.bindings[0] =
        VkVertexInputBindingDescription{0, kGeometryStride, VK_VERTEX_INPUT_RATE_VERTEX};
    uint32_t count = 0;
    const auto add = [&state, &count](uint32_t location, uint32_t binding,
        VkFormat format, uint32_t offset)
    {
        state.attributes[count++] =
            VkVertexInputAttributeDescription{location, binding, format, offset};
    };
    add(0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0);
    add(1, 0, VK_FORMAT_R8G8B8A8_UNORM, 12);
    add(2, 0, VK_FORMAT_R8G8B8A8_UNORM, 16);
    add(3, 0, VK_FORMAT_R8G8B8A8_UNORM, 20);
    if (tree)
    {
        add(4, 0, VK_FORMAT_R16G16B16A16_SINT, kUv24);
        state.bindings[1] =
            VkVertexInputBindingDescription{1, kInstanceBytes, VK_VERTEX_INPUT_RATE_INSTANCE};
        add(5, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0);
        add(6, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 16);
        add(7, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 32);
        add(8, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 48);
        state.bindingCount = 2;
        state.attributeCount = count;
        return state;
    }
    add(4, 0, VK_FORMAT_R16G16_SINT, hemiUv ? kUv24 : kUv28);
    if (hemiUv)
        add(5, 0, VK_FORMAT_R16G16_SINT, kUv28);
    state.bindingCount = 1;
    state.attributeCount = count;
    return state;
}

constexpr bool sameBinding(const VkVertexInputBindingDescription& a,
    uint32_t binding, uint32_t stride, VkVertexInputRate rate)
{
    return a.binding == binding && a.stride == stride && a.inputRate == rate;
}

constexpr bool sameAttr(const VkVertexInputAttributeDescription& a,
    uint32_t location, uint32_t binding, VkFormat format, uint32_t offset)
{
    return a.location == location && a.binding == binding &&
        a.format == format && a.offset == offset;
}

constexpr VertexInputState kUv24Input = makeVertexInput(false, true);
constexpr VertexInputState kUv28Input = makeVertexInput(false, false);
constexpr VertexInputState kTreeInput = makeVertexInput(true, false);

// Compile-time regression against the actual produced vertex-input arrays.
static_assert(kUv24Input.bindingCount == 1 && kUv24Input.attributeCount == 6,
    "UV24 static layout must have 1 binding and 6 attributes");
static_assert(sameBinding(kUv24Input.bindings[0], 0, 32, VK_VERTEX_INPUT_RATE_VERTEX),
    "UV24 binding 0 mismatch");
static_assert(sameAttr(kUv24Input.attributes[0], 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0) &&
    sameAttr(kUv24Input.attributes[1], 1, 0, VK_FORMAT_R8G8B8A8_UNORM, 12) &&
    sameAttr(kUv24Input.attributes[2], 2, 0, VK_FORMAT_R8G8B8A8_UNORM, 16) &&
    sameAttr(kUv24Input.attributes[3], 3, 0, VK_FORMAT_R8G8B8A8_UNORM, 20) &&
    sameAttr(kUv24Input.attributes[4], 4, 0, VK_FORMAT_R16G16_SINT, 24) &&
    sameAttr(kUv24Input.attributes[5], 5, 0, VK_FORMAT_R16G16_SINT, 28),
    "UV24 attribute layout mismatch");

static_assert(kUv28Input.bindingCount == 1 && kUv28Input.attributeCount == 5,
    "UV28 static layout must have 1 binding and 5 attributes");
static_assert(sameBinding(kUv28Input.bindings[0], 0, 32, VK_VERTEX_INPUT_RATE_VERTEX),
    "UV28 binding 0 mismatch");
static_assert(kUv28Input.attributes[4].offset == kUv28 && kUv28Input.attributes[4].offset != kUv24,
    "UV28 TEXCOORD0 must sit at byte 28 (packed color at 24 skipped)");
static_assert(sameAttr(kUv28Input.attributes[0], 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0) &&
    sameAttr(kUv28Input.attributes[1], 1, 0, VK_FORMAT_R8G8B8A8_UNORM, 12) &&
    sameAttr(kUv28Input.attributes[2], 2, 0, VK_FORMAT_R8G8B8A8_UNORM, 16) &&
    sameAttr(kUv28Input.attributes[3], 3, 0, VK_FORMAT_R8G8B8A8_UNORM, 20) &&
    sameAttr(kUv28Input.attributes[4], 4, 0, VK_FORMAT_R16G16_SINT, 28),
    "UV28 attribute layout mismatch");

static_assert(kTreeInput.bindingCount == 2 && kTreeInput.attributeCount == 9,
    "Tree layout must have 2 bindings and 9 attributes");
static_assert(sameBinding(kTreeInput.bindings[0], 0, 32, VK_VERTEX_INPUT_RATE_VERTEX) &&
    sameBinding(kTreeInput.bindings[1], 1, 64, VK_VERTEX_INPUT_RATE_INSTANCE),
    "Tree binding layout mismatch");
static_assert(sameAttr(kTreeInput.attributes[0], 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0) &&
    sameAttr(kTreeInput.attributes[1], 1, 0, VK_FORMAT_R8G8B8A8_UNORM, 12) &&
    sameAttr(kTreeInput.attributes[2], 2, 0, VK_FORMAT_R8G8B8A8_UNORM, 16) &&
    sameAttr(kTreeInput.attributes[3], 3, 0, VK_FORMAT_R8G8B8A8_UNORM, 20) &&
    sameAttr(kTreeInput.attributes[4], 4, 0, VK_FORMAT_R16G16B16A16_SINT, 24) &&
    sameAttr(kTreeInput.attributes[5], 5, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0) &&
    sameAttr(kTreeInput.attributes[6], 6, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 16) &&
    sameAttr(kTreeInput.attributes[7], 7, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 32) &&
    sameAttr(kTreeInput.attributes[8], 8, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 48),
    "Tree attribute layout mismatch");

// One deferred G-buffer pipeline: triangle list, the given vertex input,
// dynamic viewport/scissor (the caller sets the full scissor and the
// negative-height viewport with depth 0..1), cull none, depth LESS with
// writes, no blending, one sample, the three colour attachments plus D32F.
VkPipeline makeSurfacePipeline(VkDevice device,
    const VkPipelineShaderStageCreateInfo (&stages)[2], VkPipelineLayout layout,
    const VertexInputState& vertexInput)
{
    VkPipelineVertexInputStateCreateInfo vi{
        VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vi.vertexBindingDescriptionCount = vertexInput.bindingCount;
    vi.pVertexBindingDescriptions = vertexInput.bindings.data();
    vi.vertexAttributeDescriptionCount = vertexInput.attributeCount;
    vi.pVertexAttributeDescriptions = vertexInput.attributes.data();
    VkPipelineInputAssemblyStateCreateInfo ia{
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{
        VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{
        VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_CLOCKWISE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms{
        VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{
        VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = VK_TRUE;
    ds.depthWriteEnable = VK_TRUE;
    ds.depthCompareOp = VK_COMPARE_OP_LESS;
    ds.stencilTestEnable = VK_FALSE;
    std::array<VkPipelineColorBlendAttachmentState, 3> attachments{};
    for (auto& blend : attachments)
    {
        blend.blendEnable = VK_FALSE;
        blend.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
        blend.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
        blend.colorBlendOp = VK_BLEND_OP_ADD;
        blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        blend.alphaBlendOp = VK_BLEND_OP_ADD;
        blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
            VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    }
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = static_cast<uint32_t>(attachments.size());
    cb.pAttachments = attachments.data();
    const VkDynamicState dynamicStates[]{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR,
        VK_DYNAMIC_STATE_CULL_MODE, VK_DYNAMIC_STATE_FRONT_FACE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP};
    VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dyn.dynamicStateCount = 5;
    dyn.pDynamicStates = dynamicStates;
    const std::array<VkFormat, 3> colorFormats{kIdFormat, kAlbedoFormat, kPositionFormat};
    VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = static_cast<uint32_t>(colorFormats.size());
    rendering.pColorAttachmentFormats = colorFormats.data();
    rendering.depthAttachmentFormat = kDepthFormat;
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
        "create deferred surface pipeline");
    return pipeline;
}
} // namespace

struct DeferredSurface::State
{
    // Per prepared draw ordinal: the immutable-for-frame descriptor set,
    // its aligned dynamic uniform offset, the draw's index range, the
    // instance count (1 static, the tree batch count) and the pipeline.
    struct DrawMeta
    {
        VkPipeline pipeline = VK_NULL_HANDLE;
        VkPipeline r4Pipeline = VK_NULL_HANDLE; // R4 stored-depth variant
        VkDescriptorSet set = VK_NULL_HANDLE;
        VkDeviceSize dynamicOffset = 0;
        uint32_t indexCount = 0;
        uint32_t firstIndex = 0;
        uint32_t baseVertex = 0;
        uint32_t instances = 1;
        bool tree = false;
    };

    // Per retired frame slot: the only mutable resources of this class. The
    // caller fences the slot before prepare() touches it, so the buffer
    // fill, pool reset and descriptor updates below never race an in-flight
    // submission.
    struct Slot
    {
        explicit Slot(VkDevice owner)
            : constants(owner)
        {
        }

        MappedBuffer constants; // aligned 256-byte DeferredConstants rows
        VkDescriptorPool pool = VK_NULL_HANDLE;
        uint32_t poolCapacity = 0;
        std::vector<VkDescriptorSet> sets;
        std::vector<DrawMeta> draws;
        uint64_t lastSerial = 0;
        uint64_t preparedSerial = 0;
        bool used = false;
        bool prepared = false;
        bool recorded = false;
    };

    template <size_t... I>
    static std::array<Slot, Ui::slotCount> makeSlots(VkDevice device, std::index_sequence<I...>)
    {
        return std::array<Slot, Ui::slotCount>{(static_cast<void>(I), Slot{device})...};
    }

    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties memoryProperties{};
    VkDeviceSize offsetAlignment = 1;
    vk_game::Log log = nullptr;
    const Textures& textures;
    uint32_t textureCount = 0;
    std::vector<level_surface::Binding> bindings;
    std::vector<uint32_t> uvOffsets;
    std::array<Slot, Ui::slotCount> slots;

    // Static resources shared by every prepare and record.
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    VkSampler hemiSampler = VK_NULL_HANDLE;
    VkShaderModule vsMainModule = VK_NULL_HANDLE;
    VkShaderModule vsUv28Module = VK_NULL_HANDLE;
    VkShaderModule vsTreeModule = VK_NULL_HANDLE;
    VkShaderModule psMainModule = VK_NULL_HANDLE;
    VkShaderModule psArefModule = VK_NULL_HANDLE;
    VkShaderModule vsTrunkModule = VK_NULL_HANDLE;
    VkShaderModule vsBranchModule = VK_NULL_HANDLE;
    VkPipeline pipelineTrunk = VK_NULL_HANDLE;
    VkPipeline pipelineBranch = VK_NULL_HANDLE;
    // Trees whose R4 vertex shader clamps the hemisphere: still, trunk, branch.
    std::array<VkShaderModule, 3> vsClampModules{};
    std::array<VkPipeline, 3> clampPipelines{};
    VkSampler waveSampler = VK_NULL_HANDLE;
    VkPipeline pipelineUv24Aref = VK_NULL_HANDLE;
    VkPipeline pipelineUv28Aref = VK_NULL_HANDLE;
    VkPipeline pipelineUv24 = VK_NULL_HANDLE;
    VkPipeline pipelineUv28 = VK_NULL_HANDLE;
    VkPipeline pipelineTree = VK_NULL_HANDLE;
    // Submit-route variants: uv24, uv28, tree, uv24 aref, uv28 aref.
    VkShaderModule psR4Module = VK_NULL_HANDLE;
    VkShaderModule psArefR4Module = VK_NULL_HANDLE;
    std::array<VkPipeline, 5> r4Pipelines{};

    State(VkPhysicalDevice phys, VkDevice dev, vk_game::Log callback, const Textures& tex,
        uint32_t texCount, const std::vector<level_surface::Binding>& bindingList,
        const std::vector<uint32_t>& offsetList)
        : physical(phys), device(dev), log(callback), textures(tex), textureCount(texCount),
        bindings(bindingList), uvOffsets(offsetList),
        slots(makeSlots(dev, std::make_index_sequence<Ui::slotCount>()))
    {
        // Null handles and unusable inputs are rejected before any Vulkan
        // call is made with them.
        check(dev != VK_NULL_HANDLE, "Vulkan DeferredSurface requires a valid device");
        check(phys != VK_NULL_HANDLE, "Vulkan DeferredSurface requires a valid physical device");
        check(textureCount != 0, "Vulkan DeferredSurface requires a nonzero texture count");
        check(!bindings.empty(), "Vulkan DeferredSurface requires at least the reserved binding 0");
        check(!uvOffsets.empty(), "Vulkan DeferredSurface requires at least one vertex buffer layout");
        // bindings[0] is reserved and never referenced; every real binding
        // must already be fail-closed valid (level_surface::resolve rules)
        // against exactly the textureCount this class was built with.
        for (uint32_t id = 1; id < bindings.size(); ++id)
        {
            const level_surface::Binding& binding = bindings[id];
            check(static_cast<uint32_t>(binding.kind) <= static_cast<uint32_t>(level_surface::Kind::Cutout),
                "Vulkan DeferredSurface surface binding kind out of range");
            check(std::isfinite(binding.scale) && binding.scale > 0.0f,
                "Vulkan DeferredSurface surface binding scale invalid");
            check(std::isfinite(binding.alphaRef) && binding.alphaRef >= 0.0f &&
                    binding.alphaRef <= 1.0f,
                "Vulkan DeferredSurface surface binding alphaRef invalid");
            for (const uint32_t image : binding.images)
                check(image < textureCount, "Vulkan DeferredSurface surface binding image out of range");
        }
        for (const uint32_t uvOffset : uvOffsets)
        {
            check(uvOffset == 0 || uvOffset == kUv24 || uvOffset == kUv28 ||
                    uvOffset == vk_game::treeLayout,
                "Vulkan DeferredSurface vertex buffer layout tag invalid");
        }
        vkGetPhysicalDeviceMemoryProperties(physical, &memoryProperties);
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physical, &properties);
        offsetAlignment = static_cast<VkDeviceSize>(properties.limits.minUniformBufferOffsetAlignment);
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
        // Caller contract: the device is idle for this instance when the
        // last reference dies (same retirement discipline as DeferredLighting).
        destroyAll();
    }

    void destroyAll() noexcept
    {
        if (pipelineUv28Aref)
            vkDestroyPipeline(device, pipelineUv28Aref, nullptr);
        if (pipelineUv24Aref)
            vkDestroyPipeline(device, pipelineUv24Aref, nullptr);
        pipelineUv28Aref = pipelineUv24Aref = VK_NULL_HANDLE;
        if (pipelineTrunk)
            vkDestroyPipeline(device, pipelineTrunk, nullptr);
        if (pipelineBranch)
            vkDestroyPipeline(device, pipelineBranch, nullptr);
        if (vsTrunkModule)
            vkDestroyShaderModule(device, vsTrunkModule, nullptr);
        if (vsBranchModule)
            vkDestroyShaderModule(device, vsBranchModule, nullptr);
        if (waveSampler)
            vkDestroySampler(device, waveSampler, nullptr);
        for (VkPipeline& pipeline : clampPipelines)
        {
            if (pipeline)
                vkDestroyPipeline(device, pipeline, nullptr);
            pipeline = VK_NULL_HANDLE;
        }
        for (VkShaderModule& shader : vsClampModules)
        {
            if (shader)
                vkDestroyShaderModule(device, shader, nullptr);
            shader = VK_NULL_HANDLE;
        }
        pipelineTrunk = pipelineBranch = VK_NULL_HANDLE;
        vsTrunkModule = vsBranchModule = VK_NULL_HANDLE;
        waveSampler = VK_NULL_HANDLE;
        for (VkPipeline& pipeline : r4Pipelines)
        {
            if (pipeline)
                vkDestroyPipeline(device, pipeline, nullptr);
            pipeline = VK_NULL_HANDLE;
        }
        for (VkShaderModule* shader : {&psR4Module, &psArefR4Module})
        {
            if (*shader)
                vkDestroyShaderModule(device, *shader, nullptr);
            *shader = VK_NULL_HANDLE;
        }
        if (pipelineTree)
            vkDestroyPipeline(device, pipelineTree, nullptr);
        if (pipelineUv28)
            vkDestroyPipeline(device, pipelineUv28, nullptr);
        if (pipelineUv24)
            vkDestroyPipeline(device, pipelineUv24, nullptr);
        pipelineTree = VK_NULL_HANDLE;
        pipelineUv28 = VK_NULL_HANDLE;
        pipelineUv24 = VK_NULL_HANDLE;
        if (vsMainModule)
            vkDestroyShaderModule(device, vsMainModule, nullptr);
        if (vsUv28Module)
            vkDestroyShaderModule(device, vsUv28Module, nullptr);
        if (vsTreeModule)
            vkDestroyShaderModule(device, vsTreeModule, nullptr);
        if (psArefModule)
            vkDestroyShaderModule(device, psArefModule, nullptr);
        psArefModule = VK_NULL_HANDLE;
        if (psMainModule)
            vkDestroyShaderModule(device, psMainModule, nullptr);
        vsMainModule = VK_NULL_HANDLE;
        vsUv28Module = VK_NULL_HANDLE;
        vsTreeModule = VK_NULL_HANDLE;
        psMainModule = VK_NULL_HANDLE;
        for (auto& slot : slots)
        {
            if (slot.pool)
                vkDestroyDescriptorPool(device, slot.pool, nullptr);
            slot.pool = VK_NULL_HANDLE;
            slot.poolCapacity = 0;
            slot.sets.clear();
            slot.draws.clear();
            slot.constants.clear();
            slot.lastSerial = 0;
            slot.preparedSerial = 0;
            slot.used = false;
            slot.prepared = false;
            slot.recorded = false;
        }
        if (hemiSampler)
            vkDestroySampler(device, hemiSampler, nullptr);
        hemiSampler = VK_NULL_HANDLE;
        if (pipelineLayout)
            vkDestroyPipelineLayout(device, pipelineLayout, nullptr);
        pipelineLayout = VK_NULL_HANDLE;
        if (setLayout)
            vkDestroyDescriptorSetLayout(device, setLayout, nullptr);
        setLayout = VK_NULL_HANDLE;
    }

    void createStatic()
    {
        // One shared set layout: the draw constants at binding 0 (vertex and
        // fragment, the DX12 b0 is all-visibility) and the pinned pixel
        // selectors — textures 4..15 (t0..t11) and samplers 16/17.
        VkDescriptorSetLayoutBinding setBindings[]{
            {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1,
                VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {4, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {5, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {6, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {7, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {8, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {9, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {10, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {11, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {12, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {13, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {14, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {15, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {16, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            {17, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
            // Tree wind: b1, t12 and s2 of the N7 surface_wind modules.
            {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr},
            {28, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr},
            {50, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr},
        };
        VkDescriptorSetLayoutCreateInfo setInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        setInfo.bindingCount =
            static_cast<uint32_t>(sizeof(setBindings) / sizeof(setBindings[0]));
        setInfo.pBindings = setBindings;
        require(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &setLayout),
            "create deferred surface descriptor set layout");
        VkPipelineLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        layoutInfo.setLayoutCount = 1;
        layoutInfo.pSetLayouts = &setLayout;
        require(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &pipelineLayout),
            "create deferred surface pipeline layout");

        // Binding 17, the DX12 smp_hemi twin: min/mag linear, clamp in
        // every axis, mip 0 pinned (point mip filtering, MaxLOD 0), no
        // anisotropy, no comparison, transparent-black border.
        VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sampler.magFilter = VK_FILTER_LINEAR;
        sampler.minFilter = VK_FILTER_LINEAR;
        sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler.mipLodBias = 0.0f;
        sampler.maxAnisotropy = 1.0f;
        sampler.compareOp = VK_COMPARE_OP_NEVER;
        sampler.minLod = 0.0f;
        sampler.maxLod = 0.0f;
        sampler.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
        require(vkCreateSampler(device, &sampler, nullptr, &hemiSampler),
            "create deferred surface hemi sampler");

        // The three pipelines over the real reflected modules: UV24 static
        // (carries the lightmap second coordinate), UV28 static (legal zero
        // hemi UV, no extra fetch) and the instanced tree with the deferred
        // TBN attributes. All share surfacePSMain.
        const VkPipelineShaderStageCreateInfo vsMainStage = shaderStage(device, vsMainModule,
            VK_SHADER_STAGE_VERTEX_BIT, deferred_spv::surfaceVSMain, "VSMain");
        const VkPipelineShaderStageCreateInfo vsUv28Stage = shaderStage(device, vsUv28Module,
            VK_SHADER_STAGE_VERTEX_BIT, deferred_spv::surface28VSMain, "VSMain");
        const VkPipelineShaderStageCreateInfo vsTreeStage = shaderStage(device, vsTreeModule,
            VK_SHADER_STAGE_VERTEX_BIT, deferred_spv::surfaceVSTree, "VSTree");
        const VkPipelineShaderStageCreateInfo psMainStage = shaderStage(device, psMainModule,
            VK_SHADER_STAGE_FRAGMENT_BIT, deferred_spv::surfacePSMain, "PSMain");
        VkPipelineShaderStageCreateInfo uv24Stages[]{vsMainStage, psMainStage};
        pipelineUv24 = makeSurfacePipeline(device, uv24Stages, pipelineLayout, kUv24Input);
        VkPipelineShaderStageCreateInfo uv28Stages[]{vsUv28Stage, psMainStage};
        pipelineUv28 = makeSurfacePipeline(device, uv28Stages, pipelineLayout, kUv28Input);
        VkPipelineShaderStageCreateInfo treeStages[]{vsTreeStage, psMainStage};
        pipelineTree = makeSurfacePipeline(device, treeStages, pipelineLayout, kTreeInput);

        sampler = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
        sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        sampler.maxLod = VK_LOD_CLAMP_NONE;
        require(vkCreateSampler(device, &sampler, nullptr, &waveSampler), "create deferred surface wave sampler");
        // N7 V3b: static def_aref draws with parallax clip at the shifted UV.
        const VkPipelineShaderStageCreateInfo psArefStage = shaderStage(device, psArefModule,
            VK_SHADER_STAGE_FRAGMENT_BIT, deferred_spv::surfaceArefPSMain, "PSMain");
        VkPipelineShaderStageCreateInfo uv24ArefStages[]{vsMainStage, psArefStage};
        pipelineUv24Aref = makeSurfacePipeline(device, uv24ArefStages, pipelineLayout, kUv24Input);
        VkPipelineShaderStageCreateInfo uv28ArefStages[]{vsUv28Stage, psArefStage};
        pipelineUv28Aref = makeSurfacePipeline(device, uv28ArefStages, pipelineLayout, kUv28Input);

        const VkPipelineShaderStageCreateInfo psR4Stage = shaderStage(device, psR4Module,
            VK_SHADER_STAGE_FRAGMENT_BIT, deferred_spv::surfaceR4PSMain, "PSMain");
        const VkPipelineShaderStageCreateInfo psArefR4Stage = shaderStage(device, psArefR4Module,
            VK_SHADER_STAGE_FRAGMENT_BIT, deferred_spv::surfaceArefR4PSMain, "PSMain");
        // Wind trees exist on the submit route only, so they store R4's offset depth.
        VkPipelineShaderStageCreateInfo trunkStages[]{shaderStage(device, vsTrunkModule, VK_SHADER_STAGE_VERTEX_BIT,
            n7_spv::surface_wind_trunk_VSTree, "VSTree"), psR4Stage};
        pipelineTrunk = makeSurfacePipeline(device, trunkStages, pipelineLayout, kTreeInput);
        VkPipelineShaderStageCreateInfo branchStages[]{shaderStage(device, vsBranchModule, VK_SHADER_STAGE_VERTEX_BIT,
            n7_spv::surface_wind_branch_VSTree, "VSTree"), psR4Stage};
        pipelineBranch = makeSurfacePipeline(device, branchStages, pipelineLayout, kTreeInput);
        const VkPipelineShaderStageCreateInfo clampStages[]{
            shaderStage(device, vsClampModules[0], VK_SHADER_STAGE_VERTEX_BIT,
                n7_spv::surface_clamp_VSTree, "VSTree"),
            shaderStage(device, vsClampModules[1], VK_SHADER_STAGE_VERTEX_BIT,
                n7_spv::surface_wind_clamp_trunk_VSTree, "VSTree"),
            shaderStage(device, vsClampModules[2], VK_SHADER_STAGE_VERTEX_BIT,
                n7_spv::surface_wind_clamp_branch_VSTree, "VSTree")};
        for (size_t i = 0; i < clampPipelines.size(); ++i)
        {
            VkPipelineShaderStageCreateInfo stages[]{clampStages[i], psR4Stage};
            clampPipelines[i] = makeSurfacePipeline(device, stages, pipelineLayout, kTreeInput);
        }

        VkPipelineShaderStageCreateInfo uv24R4[]{vsMainStage, psR4Stage};
        r4Pipelines[0] = makeSurfacePipeline(device, uv24R4, pipelineLayout, kUv24Input);
        VkPipelineShaderStageCreateInfo uv28R4[]{vsUv28Stage, psR4Stage};
        r4Pipelines[1] = makeSurfacePipeline(device, uv28R4, pipelineLayout, kUv28Input);
        VkPipelineShaderStageCreateInfo treeR4[]{vsTreeStage, psR4Stage};
        r4Pipelines[2] = makeSurfacePipeline(device, treeR4, pipelineLayout, kTreeInput);
        VkPipelineShaderStageCreateInfo uv24ArefR4[]{vsMainStage, psArefR4Stage};
        r4Pipelines[3] = makeSurfacePipeline(device, uv24ArefR4, pipelineLayout, kUv24Input);
        VkPipelineShaderStageCreateInfo uv28ArefR4[]{vsUv28Stage, psArefR4Stage};
        r4Pipelines[4] = makeSurfacePipeline(device, uv28ArefR4, pipelineLayout, kUv28Input);
    }

    // Full fail-closed consistency proof; const and slot-free so it is also
    // the pre-acquire entry point.
    void validate(const vk_game::FlatScene& scene, const vk_game::DeferredPacket& packet) const
    {
        check(scene.generation != 0, "Vulkan DeferredSurface zero scene generation");
        check(packet.generation == scene.generation,
            "Vulkan DeferredSurface packet generation does not match the scene");
        check(scene.count <= kMaxDraws,
            "Vulkan DeferredSurface draw count exceeds the pass bound");
        check(scene.draws != nullptr || scene.count == 0,
            "Vulkan DeferredSurface missing draw list");
        check(scene.vp != nullptr, "Vulkan DeferredSurface missing scene projection");
        for (uint32_t i = 0; i < 16u; ++i)
            check(std::isfinite(scene.vp[i]), "Vulkan DeferredSurface non-finite scene projection");
        check(scene.atmosphere != nullptr, "Vulkan DeferredSurface missing atmosphere");
        check(level_atmosphere::validate(*scene.atmosphere),
            "Vulkan DeferredSurface invalid atmosphere");
        for (uint32_t i = 0; i < 16u; ++i)
            check(std::isfinite(packet.view[i]), "Vulkan DeferredSurface non-finite packet view");
        check(std::isfinite(packet.wetness), "Vulkan DeferredSurface non-finite packet wetness");

        // The three static streams are ordinal-dense over exactly the draw
        // list the scene carries (active-empty keeps count zero with no
        // dereferenced pointer).
        check(packet.staticMaterialCount == scene.count,
            "Vulkan DeferredSurface static material count does not match the draw list");
        check(packet.staticGlossCount == scene.count,
            "Vulkan DeferredSurface static gloss count does not match the draw list");
        check(packet.staticHemiCount == scene.count,
            "Vulkan DeferredSurface static hemisphere count does not match the draw list");
        check(packet.staticMaterial != nullptr || scene.count == 0,
            "Vulkan DeferredSurface missing static material rows");
        check(packet.staticGloss != nullptr || scene.count == 0,
            "Vulkan DeferredSurface missing static gloss rows");
        check(packet.staticHemi != nullptr || scene.count == 0,
            "Vulkan DeferredSurface missing static hemisphere rows");

        // Tree batches name tree draws by dense ordinal, sorted exactly
        // once, each with a nonzero borrowed instance row.
        check(scene.batchCount <= scene.count,
            "Vulkan DeferredSurface tree batch count exceeds the draw list");
        check(scene.batches != nullptr || scene.batchCount == 0,
            "Vulkan DeferredSurface missing tree batches");
        std::vector<uint8_t> treeFlags(static_cast<size_t>(scene.count), 0);
        uint32_t lastOrdinal = 0;
        for (uint32_t i = 0; i < scene.batchCount; ++i)
        {
            const vk_game::TreeBatch& batch = scene.batches[i];
            check(batch.ordinal < scene.count && (i == 0 || batch.ordinal > lastOrdinal),
                "Vulkan DeferredSurface tree batch ordinals not sorted exactly once");
            check(batch.lod >= -1, "Vulkan DeferredSurface invalid tree batch lod");
            check(batch.count != 0 && batch.instances != nullptr,
                "Vulkan DeferredSurface empty tree batch instances");
            treeFlags[batch.ordinal] = 1;
            lastOrdinal = batch.ordinal;
        }

        for (uint32_t ordinal = 0; ordinal < scene.count; ++ordinal)
        {
            const level_view::Draw& draw = scene.draws[ordinal];
            check(draw.ordinal == ordinal, "Vulkan DeferredSurface draw list not ordinal-dense");
            check(draw.visual != UINT32_MAX, "Vulkan DeferredSurface invalid draw visual");
            check(draw.material != 0 && draw.material < bindings.size(),
                "Vulkan DeferredSurface surface binding id out of range");
            check(draw.vb < uvOffsets.size(),
                "Vulkan DeferredSurface vertex buffer layout out of range");
            check(draw.stride == kGeometryStride,
                "Vulkan DeferredSurface unsupported surface vertex stride");
            check(draw.baseVertex <= INT32_MAX,
                "Vulkan DeferredSurface draw baseVertex overflow");
            check(draw.vertexCount != 0, "Vulkan DeferredSurface empty surface vertex range");
            check(draw.indexCount != 0 && draw.indexCount % 3u == 0,
                "Vulkan DeferredSurface invalid surface index count");
            check(static_cast<uint64_t>(draw.firstIndex) + draw.indexCount <= 0xffffffffull,
                "Vulkan DeferredSurface surface index range overflow");
            const uint32_t uvOffset = uvOffsets[draw.vb];
            const bool tree = treeFlags[ordinal] != 0;
            check((uvOffset == vk_game::treeLayout) == tree,
                "Vulkan DeferredSurface tree layout inconsistent with the draw kind");
            check(tree || uvOffset == kUv24 || uvOffset == kUv28,
                "Vulkan DeferredSurface unsupported static vertex buffer layout");

            const float material = packet.staticMaterial[ordinal];
            check(std::isfinite(material) && material >= 0.0f && material <= 4.0f / 3.0f,
                "Vulkan DeferredSurface static material out of range");
            const level_gloss::Binding& gloss = packet.staticGloss[ordinal];
            check(level_gloss::validateParallax(gloss, textureCount),
                "Vulkan DeferredSurface invalid static gloss binding");
            const level_hemi::Binding& hemi = packet.staticHemi[ordinal];
            check(static_cast<uint32_t>(hemi.source) <=
                    static_cast<uint32_t>(level_hemi::Source::Tree),
                "Vulkan DeferredSurface hemisphere source out of range");
            check(hemi.image < textureCount,
                "Vulkan DeferredSurface hemisphere image out of range");

            // Source consistency, exactly the classification
            // level_hemi::resolve ran engine-side: the DLL never re-derives
            // it, only proves the packed words against the packed scene.
            const level_surface::Binding& binding = bindings[draw.material];
            const bool sourceTree = hemi.source == level_hemi::Source::Tree;
            check(sourceTree == tree,
                "Vulkan DeferredSurface tree hemisphere source inconsistent with the draw kind");
            if (hemi.source == level_hemi::Source::Lightmap)
            {
                check(uvOffset == kUv24,
                    "Vulkan DeferredSurface lightmap hemisphere on a layout without UV1");
                check(binding.kind != level_surface::Kind::Terrain,
                    "Vulkan DeferredSurface lightmap hemisphere on a terrain surface");
            }
            else if (hemi.source == level_hemi::Source::Terrain)
            {
                check(binding.kind == level_surface::Kind::Terrain,
                    "Vulkan DeferredSurface terrain hemisphere on a non-terrain surface");
            }
            else if (hemi.source == level_hemi::Source::Vertex)
            {
                check(binding.kind != level_surface::Kind::Terrain,
                    "Vulkan DeferredSurface vertex hemisphere on a terrain surface");
            }
            else if (hemi.source == level_hemi::Source::Tree)
            {
                check(binding.kind != level_surface::Kind::Terrain,
                    "Vulkan DeferredSurface tree hemisphere on a terrain surface");
            }
            if (hemi.source != level_hemi::Source::Lightmap)
            {
                check(hemi.image == binding.images[0],
                    "Vulkan DeferredSurface hemisphere image must be the surface base");
            }
        }
    }

    // Reset-or-grow for one fenced slot's pool. Growing creates the bigger
    // pool before releasing the smaller one, so a failure keeps capacity.
    void ensurePool(Slot& slot, uint32_t count)
    {
        if (slot.pool != VK_NULL_HANDLE && count <= slot.poolCapacity)
        {
            require(vkResetDescriptorPool(device, slot.pool, 0),
                "reset deferred surface descriptor pool");
            return;
        }
        const uint32_t capacity = std::max(count, slot.poolCapacity * 2u);
        check(12u * capacity / 12u == capacity && 2u * capacity / 2u == capacity,
            "Vulkan DeferredSurface descriptor pool capacity overflow");
        const std::array<VkDescriptorPoolSize, 4> poolSizes{
            VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, capacity},
            VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 13u * capacity},
            VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_SAMPLER, 3u * capacity},
            VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, capacity},
        };
        VkDescriptorPoolCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        info.maxSets = capacity;
        info.poolSizeCount = static_cast<uint32_t>(poolSizes.size());
        info.pPoolSizes = poolSizes.data();
        VkDescriptorPool pool = VK_NULL_HANDLE;
        require(vkCreateDescriptorPool(device, &info, nullptr, &pool),
            "create deferred surface descriptor pool");
        if (slot.pool)
            vkDestroyDescriptorPool(device, slot.pool, nullptr);
        slot.pool = pool;
        slot.poolCapacity = capacity;
    }

    void prepare(const vkwsi::Frame& frame, const vk_game::FlatScene& scene,
        const vk_game::DeferredPacket& packet, const vk_frame::StaticExtra* extra, const vk_frame::Wind* wind)
    {
        // ---- Validation: nothing mutates before every guard passes. ----
        validate(scene, packet);
        check(frame.cmd != VK_NULL_HANDLE,
            "Vulkan DeferredSurface prepare without a command buffer");
        check(frame.slot < Ui::slotCount, "Vulkan DeferredSurface frame slot out of range");
        check(frame.extent.width != 0 && frame.extent.height != 0,
            "Vulkan DeferredSurface empty frame extent");
        Slot& slot = slots[frame.slot];
        check(!slot.used || frame.serial > slot.lastSerial,
            "Vulkan DeferredSurface serial already consumed by this slot");

        // Tree flags and instance counts, one dense pass over the batches.
        std::vector<uint8_t> treeFlags(static_cast<size_t>(scene.count), 0);
        std::vector<uint32_t> treeInstances(static_cast<size_t>(scene.count), 0);
        for (uint32_t i = 0; i < scene.batchCount; ++i)
        {
            const vk_game::TreeBatch& batch = scene.batches[i];
            treeFlags[batch.ordinal] = 1;
            treeInstances[batch.ordinal] = batch.count;
        }

        // ---- Mutation starts here (validated slot, buffers, descriptors).
        // Reset prior prepared/recorded state on this fenced slot before any
        // buffer growth or descriptor pool reset, so a mid-prepare failure
        // cannot leave stale draws/sets marked ready for record().
        slot.prepared = false;
        slot.recorded = false;
        slot.preparedSerial = 0;
        slot.draws.clear();
        slot.sets.clear();
        const VkDeviceSize stride = alignUp(kConstantsBytes, offsetAlignment);
        // The wind block follows the draw rows.
        const VkDeviceSize windOffset = stride * static_cast<VkDeviceSize>(std::max(scene.count, 1u));
        constexpr VkDeviceSize kWindBytes = 48;
        const VkDeviceSize constantsBytes = windOffset + kWindBytes;
        check(!wind || wind->image < textureCount, "Vulkan DeferredSurface wind image out of range");
        check(constantsBytes >= stride,
            "Vulkan DeferredSurface constant buffer arithmetic overflow");
        slot.constants.ensure(memoryProperties, constantsBytes,
            VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
        check(slot.constants.capacity >= constantsBytes,
            "Vulkan DeferredSurface constant buffer capacity below the draw rows");
        // One pool reset and one set allocation per prepare, sized to the
        // whole draw list: the slot is fenced, so the retired sets are no
        // longer referenced by any submission.
        if (scene.count > 0)
        {
            ensurePool(slot, scene.count);
            slot.sets.resize(scene.count);
            const std::vector<VkDescriptorSetLayout> layouts(
                static_cast<size_t>(scene.count), setLayout);
            VkDescriptorSetAllocateInfo allocate{
                VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            allocate.descriptorPool = slot.pool;
            allocate.descriptorSetCount = scene.count;
            allocate.pSetLayouts = layouts.data();
            require(vkAllocateDescriptorSets(device, &allocate, slot.sets.data()),
                "allocate deferred surface descriptor sets");
        }
        slot.draws.clear();
        slot.draws.reserve(scene.count);
        if (wind)
        {
            const float words[12]{wind->direction, wind->velocity, 0.f, 0.f, wind->anim[0], wind->anim[1],
                wind->anim[2], 0.f, wind->setup[0], wind->setup[1], wind->setup[2], wind->setup[3]};
            static_assert(sizeof(words) == kWindBytes);
            std::memcpy(slot.constants.mapped + static_cast<size_t>(windOffset), words, sizeof(words));
        }

        uint32_t trees = 0;
        for (uint32_t ordinal = 0; ordinal < scene.count; ++ordinal)
        {
            const level_view::Draw& draw = scene.draws[ordinal];
            const level_surface::Binding& binding = bindings[draw.material];
            const level_gloss::Binding& gloss = packet.staticGloss[ordinal];
            const level_hemi::Binding& hemi = packet.staticHemi[ordinal];
            const bool tree = treeFlags[ordinal] != 0;
            trees += tree ? 1u : 0u;

            // Per-draw constants, exactly the DX12 deferred bind fill.
            level_surface::DeferredConstants constants{};
            static_assert(sizeof(constants.viewProjection) == 16u * sizeof(float),
                "DeferredConstants::viewProjection must mirror 16 floats");
            std::memcpy(constants.viewProjection, scene.vp, sizeof(constants.viewProjection));
            constants.visual = draw.visual;
            constants.material = draw.material;
            constants.kind = static_cast<uint32_t>(binding.kind);
            constants.scale = binding.scale;
            constants.alphaRef = binding.alphaRef;
            constants.lit = 1;
            constants.materialValue = packet.staticMaterial[ordinal];
            constants.hemiSource = static_cast<uint32_t>(hemi.source);
            constants.atmosphere = *scene.atmosphere;
            // ABI 13: a def_aref draw arrives with a Diagnostic binding and
            // M1 clips only kind 3, so the override sets both words.
            const bool cutout = extra && extra[ordinal].cutout;
            if (cutout)
            {
                constants.kind = static_cast<uint32_t>(level_surface::Kind::Cutout);
                constants.alphaRef = extra[ordinal].alphaRef;
            }
            // Static parallax words into the geometry-only atmosphere
            // mirror (documented byte layout in level_surface_shader.h):
            // sky.rgb + fogNear carry pom xyzw, fog.r the Classic
            // parallaxHeight (else 0) and fog.g the parallax mode as float.
            constants.atmosphere.sky[0] = gloss.pom[0];
            constants.atmosphere.sky[1] = gloss.pom[1];
            constants.atmosphere.sky[2] = gloss.pom[2];
            constants.atmosphere.fogNear = gloss.pom[3];
            constants.atmosphere.fog[0] = gloss.parallaxHeight;
            constants.atmosphere.fog[1] =
                static_cast<float>(static_cast<uint32_t>(gloss.parallax));
            std::memcpy(constants.view, packet.view, sizeof(constants.view));
            constants.glossMode = static_cast<uint32_t>(gloss.mode);
            // Flat carries the real stage-1 m_detail_scale in
            // flatDetailScale (0 when plain); every other mode keeps the
            // stage-0 scale.
            constants.glossScale = gloss.mode == level_gloss::Mode::Flat
                ? gloss.flatDetailScale
                : gloss.scale;
            // Foliage flora gloss is the CPU lerp of the binding dry/wet
            // with the actual view wetness; other modes carry 0.
            constants.floraGloss = gloss.mode == level_gloss::Mode::Foliage
                ? gloss.dry + (gloss.wet - gloss.dry) * packet.wetness
                : 0.0f;
            constants.wetness = packet.wetness;

            const VkDeviceSize offset = stride * static_cast<VkDeviceSize>(ordinal);
            check(offset + kConstantsBytes <= constantsBytes,
                "Vulkan DeferredSurface uniform row offset arithmetic overflow");
            std::memcpy(slot.constants.mapped + static_cast<size_t>(offset), &constants,
                static_cast<size_t>(kConstantsBytes));

            // One immutable-for-frame descriptor set over the exact DX12
            // consumed selectors: t0..t5 the surface images, t6 the supplied
            // hemisphere image, t7..t10 the gloss switches (foliage normal,
            // detail and correction remaps, base for every unused slot) and
            // t11 the height image (base when the draw needs none), plus
            // samplers 16/17. All ids were validated against textureCount.
            std::array<uint32_t, 12> ids{
                binding.images[0], binding.images[1], binding.images[2],
                binding.images[3], binding.images[4], binding.images[5],
                hemi.image, 0u, 0u, 0u, 0u, 0u,
            };
            for (uint32_t j = 0; j < 4u; ++j)
            {
                uint32_t glossImage = gloss.images[j];
                if (j == 0 && gloss.mode == level_gloss::Mode::Foliage)
                    glossImage = gloss.foliageNormal;
                else if (j == 2 &&
                    (gloss.mode == level_gloss::Mode::DetailBump ||
                        (gloss.mode == level_gloss::Mode::Flat &&
                            gloss.detailImage != level_gloss::unused)))
                    glossImage = gloss.detailImage;
                else if (j == 3 && gloss.mode == level_gloss::Mode::DetailBump)
                    glossImage = gloss.detailCorrection;
                if (glossImage == level_gloss::unused)
                    glossImage = binding.images[0];
                ids[7u + j] = glossImage;
            }
            ids[11u] = gloss.parallax == level_gloss::Parallax::None
                ? binding.images[0]
                : gloss.heightImage;
            for (const uint32_t id : ids)
                check(id < textureCount, "Vulkan DeferredSurface texture id out of range");

            std::array<VkDescriptorImageInfo, 14> images{};
            for (uint32_t k = 0; k < 12u; ++k)
            {
                images[k].sampler = VK_NULL_HANDLE;
                images[k].imageView = textures.view(ids[k]);
                images[k].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            }
            images[12].sampler = textures.sampler();
            images[12].imageView = VK_NULL_HANDLE;
            images[12].imageLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            images[13].sampler = hemiSampler;
            images[13].imageView = VK_NULL_HANDLE;
            images[13].imageLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            const VkDescriptorBufferInfo constantsInfo{
                slot.constants.buffer, 0, kConstantsBytes};
            std::array<VkWriteDescriptorSet, 15> writes{};
            writes[0] = VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            writes[0].dstSet = slot.sets[ordinal];
            writes[0].dstBinding = 0;
            writes[0].descriptorCount = 1;
            writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
            writes[0].pBufferInfo = &constantsInfo;
            for (uint32_t k = 0; k < 12u; ++k)
            {
                writes[1u + k] = VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                writes[1u + k].dstSet = slot.sets[ordinal];
                writes[1u + k].dstBinding = 4u + k;
                writes[1u + k].descriptorCount = 1;
                writes[1u + k].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
                writes[1u + k].pImageInfo = &images[k];
            }
            for (uint32_t k = 0; k < 2u; ++k)
            {
                writes[13u + k] = VkWriteDescriptorSet{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                writes[13u + k].dstSet = slot.sets[ordinal];
                writes[13u + k].dstBinding = 16u + k;
                writes[13u + k].descriptorCount = 1;
                writes[13u + k].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
                writes[13u + k].pImageInfo = &images[12u + k];
            }
            vkUpdateDescriptorSets(device, static_cast<uint32_t>(writes.size()),
                writes.data(), 0, nullptr);
            // StaticExtra::wind is a level_shadow::TreeMode; only trunks and branches move.
            VkPipeline moving = VK_NULL_HANDLE;
            if (wind && tree && extra)
                moving = extra[ordinal].wind == 1u ? pipelineTrunk
                    : extra[ordinal].wind == 3u ? pipelineBranch : VK_NULL_HANDLE;
            if (moving)
            {
                const VkDescriptorBufferInfo windInfo{slot.constants.buffer, windOffset, kWindBytes};
                const VkDescriptorImageInfo wave{VK_NULL_HANDLE, textures.view(wind->image),
                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
                const VkDescriptorImageInfo waveState{waveSampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
                VkWriteDescriptorSet windWrites[3]{};
                for (auto& write : windWrites)
                {
                    write = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
                    write.dstSet = slot.sets[ordinal];
                    write.descriptorCount = 1;
                }
                windWrites[0].dstBinding = 1;
                windWrites[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
                windWrites[0].pBufferInfo = &windInfo;
                windWrites[1].dstBinding = 28;
                windWrites[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
                windWrites[1].pImageInfo = &wave;
                windWrites[2].dstBinding = 50;
                windWrites[2].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
                windWrites[2].pImageInfo = &waveState;
                vkUpdateDescriptorSets(device, 3, windWrites, 0, nullptr);
            }

            DrawMeta meta{};
            const bool shifted = cutout && gloss.parallax != level_gloss::Parallax::None;
            meta.pipeline = tree ? (moving ? moving : pipelineTree)
                : uvOffsets[draw.vb] == kUv28 ? (shifted ? pipelineUv28Aref : pipelineUv28)
                                              : (shifted ? pipelineUv24Aref : pipelineUv24);
            meta.r4Pipeline = tree && moving ? moving : r4Pipelines[tree ? 2u
                : (uvOffsets[draw.vb] == kUv28 ? 1u : 0u) + (shifted ? 3u : 0u)];
            // R4 clamps in its bump tree shaders only: wind 1 and 3 are
            // deffer_tree and deffer_tree_branch (2 is deffer_tree_s), gloss
            // Flat is their _flat form. Without tree wind the collector sends
            // wind 0, which names no shader, so nothing is clamped.
            if (tree && extra && (extra[ordinal].wind == 1u || extra[ordinal].wind == 3u) &&
                gloss.mode != level_gloss::Mode::Flat)
                meta.r4Pipeline = clampPipelines[!moving ? 0u : extra[ordinal].wind == 1u ? 1u : 2u];
            meta.set = scene.count > 0 ? slot.sets[ordinal] : VK_NULL_HANDLE;
            meta.dynamicOffset = offset;
            meta.indexCount = draw.indexCount;
            meta.firstIndex = draw.firstIndex;
            meta.baseVertex = draw.baseVertex;
            meta.instances = tree ? treeInstances[ordinal] : 1u;
            meta.tree = tree;
            slot.draws.push_back(meta);
        }
        slot.constants.flush();

        slot.preparedSerial = frame.serial;
        slot.lastSerial = frame.serial;
        slot.used = true;
        slot.prepared = true;
        slot.recorded = false;
        if (log && vk_frame_log::on())
        {
            log("R5VK deferred surface prepared slot=%u serial=%llu draws=%u trees=%u",
                frame.slot, static_cast<unsigned long long>(frame.serial), scene.count, trees);
        }
    }

    void record(const vkwsi::Frame& frame, VkBuffer geometry, VkBuffer treeInstances,
        const DeferredSurface::DrawBuffers* rows, uint32_t count, bool r4State)
    {
        // ---- Validation: nothing records before every guard passes. ----
        check(frame.cmd != VK_NULL_HANDLE,
            "Vulkan DeferredSurface record without a command buffer");
        check(frame.slot < Ui::slotCount, "Vulkan DeferredSurface frame slot out of range");
        check(frame.extent.width != 0 && frame.extent.height != 0,
            "Vulkan DeferredSurface empty frame extent");
        Slot& slot = slots[frame.slot];
        check(slot.prepared && !slot.recorded && slot.preparedSerial == frame.serial,
            "Vulkan DeferredSurface record without a prepare for this frame serial");
        check(geometry != VK_NULL_HANDLE, "Vulkan DeferredSurface missing geometry buffer");
        check(rows != nullptr || count == 0, "Vulkan DeferredSurface missing draw rows");
        check(count == slot.draws.size(),
            "Vulkan DeferredSurface row count does not match the prepared draws");
        bool needTrees = false;
        for (const DrawMeta& meta : slot.draws)
            needTrees = needTrees || meta.tree;
        check(!needTrees || treeInstances != VK_NULL_HANDLE,
            "Vulkan DeferredSurface missing tree instance buffer");
        for (uint32_t ordinal = 0; ordinal < count; ++ordinal)
        {
            const DrawMeta& meta = slot.draws[ordinal];
            const DeferredSurface::DrawBuffers& row = rows[ordinal];
            check(meta.tree ? row.instances == meta.instances : row.instances == 1u,
                "Vulkan DeferredSurface row instance count does not match the prepared draw");
            const VkDeviceSize baseVertexBytes =
                static_cast<VkDeviceSize>(meta.baseVertex) * static_cast<VkDeviceSize>(kGeometryStride);
            check(row.vbOffset + baseVertexBytes >= row.vbOffset,
                "Vulkan DeferredSurface vertex offset arithmetic overflow");
            const VkDeviceSize indexBytes =
                static_cast<VkDeviceSize>(meta.indexCount) * static_cast<VkDeviceSize>(sizeof(uint16_t));
            check(row.ibOffset % sizeof(uint16_t) == 0,
                "Vulkan DeferredSurface index offset not a multiple of the index type size");
            check(row.ibOffset + indexBytes >= row.ibOffset,
                "Vulkan DeferredSurface index offset arithmetic overflow");
            if (meta.tree)
            {
                const VkDeviceSize instanceBytes =
                    static_cast<VkDeviceSize>(meta.instances) * static_cast<VkDeviceSize>(kInstanceBytes);
                check(row.instanceOffset + instanceBytes >= row.instanceOffset,
                    "Vulkan DeferredSurface instance offset arithmetic overflow");
            }
        }

        // ---- Recording on the caller's active rendering scope. ----
        VkPipeline current = VK_NULL_HANDLE;
        for (uint32_t ordinal = 0; ordinal < count; ++ordinal)
        {
            const DrawMeta& meta = slot.draws[ordinal];
            const DeferredSurface::DrawBuffers& row = rows[ordinal];
            const VkPipeline pipeline = r4State ? meta.r4Pipeline : meta.pipeline;
            if (pipeline != current)
            {
                vkCmdBindPipeline(frame.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
                current = pipeline;
            }
            if (meta.tree)
            {
                const std::array<VkBuffer, 2> buffers{geometry, treeInstances};
                const std::array<VkDeviceSize, 2> offsets{row.vbOffset, row.instanceOffset};
                vkCmdBindVertexBuffers(frame.cmd, 0, 2, buffers.data(), offsets.data());
            }
            else
            {
                const VkBuffer buffer = geometry;
                const VkDeviceSize offset = row.vbOffset;
                vkCmdBindVertexBuffers(frame.cmd, 0, 1, &buffer, &offset);
            }
            vkCmdBindIndexBuffer(frame.cmd, geometry, row.ibOffset, VK_INDEX_TYPE_UINT16);
            // Vulkan dynamic offsets are uint32; the aligned row offsets are
            // bounded far below 4 GiB by the draw-count bound.
            const uint32_t dynamicOffset = static_cast<uint32_t>(meta.dynamicOffset);
            vkCmdBindDescriptorSets(frame.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                pipelineLayout, 0, 1, &meta.set, 1, &dynamicOffset);
            vkCmdDrawIndexed(frame.cmd, meta.indexCount, row.instances, meta.firstIndex,
                static_cast<int32_t>(meta.baseVertex), 0);
        }
        slot.recorded = true;
        if (log && vk_frame_log::on())
        {
            log("R5VK deferred surface recorded slot=%u serial=%llu draws=%u",
                frame.slot, static_cast<unsigned long long>(frame.serial), count);
        }
    }
};

DeferredSurface::DeferredSurface(VkPhysicalDevice physical, VkDevice device,
    vk_game::Log log, const Textures& textures, uint32_t textureCount,
    const std::vector<level_surface::Binding>& bindings,
    const std::vector<uint32_t>& uvOffsets)
    : state_(std::make_unique<State>(physical, device, log, textures, textureCount,
        bindings, uvOffsets))
{
}

DeferredSurface::~DeferredSurface() = default;

void DeferredSurface::validate(const vk_game::FlatScene& scene,
    const vk_game::DeferredPacket& packet) const
{
    state_->validate(scene, packet);
}

void DeferredSurface::prepare(const vkwsi::Frame& frame, const vk_game::FlatScene& scene,
    const vk_game::DeferredPacket& packet, const vk_frame::StaticExtra* extra, const vk_frame::Wind* wind)
{
    state_->prepare(frame, scene, packet, extra, wind);
}

void DeferredSurface::record(const vkwsi::Frame& frame, VkBuffer geometry,
    VkBuffer treeInstances, const DrawBuffers* rows, uint32_t count, bool r4State)
{
    // Dynamic in every G-buffer pipeline; front faces are clockwise on screen.
    if (frame.cmd)
    {
        vkCmdSetCullMode(frame.cmd, r4State ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE);
        vkCmdSetFrontFace(frame.cmd, VK_FRONT_FACE_CLOCKWISE);
        vkCmdSetDepthCompareOp(frame.cmd, r4State ? VK_COMPARE_OP_LESS_OR_EQUAL : VK_COMPARE_OP_LESS);
    }
    state_->record(frame, geometry, treeInstances, rows, count, r4State);
}

} // namespace gamevk
