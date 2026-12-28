// deferred_models.cpp — N7 M1 deferred animated-surface draw pass
// implementation.
//
// Author: GLM 5.3 Flash (Z.AI, model ID glm-5.3-flash, T3 Code), 14 December
// 2026. AI-Model: GLM 5.3 Flash (glm-5.3-flash, z.ai).
// Draw repair (coord-model-draw-fix.md): Gemini 4 Hydrogen (Medium), 15
// December 2026.
// Same credits as deferred_models.h: brief coord-model-gpu.md by GPT-6.3
// Astra (Codex); DX12 provenance from r5_native_model_bind.h and the rigid/
// skin deferred records of Muse Spark (Meta, T3 Code) at the pinned DX12 M1
// baseline fcef15e26, read via git show only; sibling residency
// deferred_model_assets.h by GLM 5.3 Flash (Z.AI, T3 Code), worker
// N71ModelAssets; ABI 12 staged from workers/N71ProducerFix (packet authors
// as listed in deferred_models.h); vkwsi, flat UI slot count and shared
// buffer helper credits as listed there; SPIR-V generation by
// compile_deferred.py (GLM-5.3-flash (T3 Code), worker N71Shaders) with the
// patch path proven by the offscreen PN harness.
//
// Vulkan 1.3 core only (dynamic rendering; this class records no barriers).
// CPU-recorded work only: prepare() runs after the caller retired the slot
// and only touches host-visible memory, descriptor sets and slot metadata;
// record() only binds pipelines, descriptors and vertex/index buffers and
// issues indexed draws on the caller's command buffer. The class never
// submits, never waits, never owns queues, fences or command buffers, never
// samples or reads back, and keeps no borrowed CPU pointer past a call.
//
// Register mapping is the pinned deferred reflection of compile_deferred.py:
// constant buffers keep bindings 0..3 (LevelRigidConstants 256 bytes /
// LevelSkinPalettes 12288 bytes / LevelModelConstants 64 bytes /
// LevelModelPN 80 bytes, all dynamic offsets), the six model textures map
// t0..t5 -> bindings 4..9 and the sampler maps s0 -> binding 16. Entry-point
// names are the real DXC names (VSDeferred/PSDeferred, HSModel/DSModel) —
// DXC never emits "main". The triangle and 3-control-point patch pipeline
// twins share one layout per family and are selected per draw exactly on
// level_model_surface::isPN, changing only when the selection changes, the
// Vulkan translation of the DX12 PSO/topology pair.

#include "deferred_models.h"

#include "buffers.h"
#include "game_deferred_spv.h"
#include "n7_spv.h"
#include "level_model_surface.h"
#include "level_rigid.h"
#include "level_rigid_shader.h"
#include "level_skin.h"
#include "level_skin_shader.h"
#include "ui.h"

#include <algorithm>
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
static_assert(vk_game::version == 17, "DeferredModels requires the staged ABI 17 headers");
static_assert(sizeof(level_model_surface::Vertex) == 32,
    "the model second stream must stay the fixed 32-byte vertex");
static_assert(offsetof(level_model_surface::Vertex, uv) == 0 &&
        offsetof(level_model_surface::Vertex, tangent) == 8 &&
        offsetof(level_model_surface::Vertex, binormal) == 20,
    "the model second stream layout is fixed");
static_assert(Ui::slotCount == 2, "DeferredModels expects the flat UI slot count");
static_assert(sizeof(level_rigid::Vertex) == 24, "rigid slot 0 stride must be 24 bytes");
static_assert(sizeof(level_skin::Vertex) == 48, "skin slot 0 stride must be 48 bytes");
static_assert(offsetof(level_skin::Vertex, joints) == 24 &&
        offsetof(level_skin::Vertex, weights) == 32,
    "skin blend indices and weights sit at 24 and 32");
static_assert(sizeof(level_rigid::DeferredConstants) == 256,
    "rigid b0 DeferredConstants must be 256 bytes");
static_assert(offsetof(level_rigid::DeferredConstants, vp) == 0,
    "vp must start at 0");
static_assert(offsetof(level_rigid::DeferredConstants, world) == 64,
    "world must start at 64");
static_assert(offsetof(level_rigid::DeferredConstants, previous) == 128,
    "previous must start at 128");
static_assert(offsetof(level_rigid::DeferredConstants, id) == 192,
    "id must start at 192");
static_assert(offsetof(level_rigid::DeferredConstants, viewRotation) == 208,
    "viewRotation must start at 208");
static_assert(sizeof(level_skin::DeferredConstants) == 256 &&
        offsetof(level_skin::DeferredConstants, vp) == 0 &&
        offsetof(level_skin::DeferredConstants, world) == 64 &&
        offsetof(level_skin::DeferredConstants, previous) == 128 &&
        offsetof(level_skin::DeferredConstants, id) == 192 &&
        offsetof(level_skin::DeferredConstants, viewRotation) == 208,
    "skin b0 DeferredConstants must mirror the rigid layout byte for byte");
static_assert(sizeof(level_skin::Palettes) == 12288,
    "b1 SkinPalettes must be 12288 bytes");

constexpr uint32_t kStreamCount = 3; // 0 rigid, 1 skin, 2 hands
constexpr uint32_t kModelTextureCount = 6;
constexpr uint32_t kIdHighBitRigid = 0x80000000u;
constexpr uint32_t kIdHighBitSkin = 0xc0000000u;
constexpr VkDeviceSize kB0Bytes = 256;
constexpr VkDeviceSize kB1Bytes = 12288;
constexpr VkDeviceSize kB2Bytes = 64;
constexpr VkDeviceSize kB3Bytes = 80;
constexpr VkFormat kIdFormat = VK_FORMAT_R32_UINT;
constexpr VkFormat kAlbedoFormat = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkFormat kPositionFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkFormat kDepthFormat = VK_FORMAT_D32_SFLOAT;

[[noreturn]] void fail(const char* message)
{
    throw std::runtime_error(message);
}

void check(bool ok, const char* message)
{
    if (!ok)
        fail(message);
}

void checkFinite(const float* values, size_t count, const char* message)
{
    for (size_t i = 0; i < count; ++i)
        check(std::isfinite(values[i]), message);
}

VkDeviceSize alignUp(VkDeviceSize value, VkDeviceSize alignment)
{
    return (value + alignment - 1) & ~(alignment - 1);
}

// One prepared draw: everything record() needs, resolved and validated
// before any slot state mutates. The three constant blocks are staged here
// (b0 DeferredConstants 256 bytes, b2 model root constants 64 bytes, b3 PN
// 80 bytes) and copied into the slot uniform buffer after it is ensured. No
// CPU pointer from the frame is kept here.
struct DrawMeta
{
    uint32_t indexCount = 0; // vkCmdDrawIndexed count (words[10]/[9])
    uint32_t firstIndex = 0; // vkCmdDrawIndexed first (words[9]/[8], base vertex 0)
    uint32_t b0Offset = 0; // dynamic offsets, alignment-checked
    uint32_t b1Offset = 0; // palettes (skin/hands only, caller buffer)
    uint32_t b2Offset = 0;
    uint32_t b3Offset = 0;
    VkDeviceSize vbOffset = 0; // N6 VB byte offset (caller buffer)
    VkDeviceSize ibOffset = 0; // N6 IB byte offset, 2-aligned (caller buffer)
    VkBuffer replicaBuffer = VK_NULL_HANDLE; // prepared assets replica VB
    VkDeviceSize replicaOffset = 0;
    VkImageView images[kModelTextureCount] = {}; // stage views, fallback stage 0
    bool patch = false; // level_model_surface::isPN mode
    bool n7 = false;    // modes 10-12: the pinned N7 modules and their bindings
    bool hudFlat = false; // Flat modules, gloss written as 0 (skin and hands only)
    uint8_t b0[kB0Bytes] = {};
    uint8_t b2[kB2Bytes] = {};
    uint8_t b3[kB3Bytes] = {};
};

// One prepared stream: the per-draw metadata in ordinal order.
struct PreparedStream
{
    std::vector<DrawMeta> draws;
};

// C++ mirror of the b2 LevelModelConstants block, filled exactly like the
// DX12 fillModelRootConstants (mode, material, scale, parallax, hemi XYZ
// with alphaRef in positive.w, zero-w negative, lighting-view translation
// except on hands).
struct ModelRootConstants
{
    uint32_t mode = 0;
    float material = 0.0f;
    float scale = 0.0f;
    float parallax = 0.0f;
    float positive[4] = {};
    float negative[4] = {};
    float translation[4] = {};
};
static_assert(sizeof(ModelRootConstants) == 64, "b2 model constants must be 64 bytes");
static_assert(offsetof(ModelRootConstants, mode) == 0, "mode must start at 0");
static_assert(offsetof(ModelRootConstants, material) == 4, "material must start at 4");
static_assert(offsetof(ModelRootConstants, positive) == 16, "positive must start at 16");
static_assert(offsetof(ModelRootConstants, negative) == 32, "negative must start at 32");
static_assert(offsetof(ModelRootConstants, translation) == 48, "translation must start at 48");

// C++ mirror of the b3 LevelModelPN block, filled exactly like the DX12
// fillModelPnConstants on every draw (tessProjection, tessFactor(tessLod),
// zero padding — also on triangle draws, whose bindings carry zeros).
struct ModelPnConstants
{
    float projection[16] = {};
    float factor = 0.0f;
    float pad[3] = {};
};
static_assert(sizeof(ModelPnConstants) == 80, "b3 PN constants must be 80 bytes");
static_assert(offsetof(ModelPnConstants, projection) == 0, "projection must start at 0");
static_assert(offsetof(ModelPnConstants, factor) == 64, "factor must start at 64");

// Dynamic uniform offsets per draw: rigid binds b0, b2, b3 (no b1); skin and
// hands bind b0, b1, b2, b3.
struct DynamicOffsetPack
{
    uint32_t count = 0;
    uint32_t offsets[4] = {};
};

constexpr DynamicOffsetPack packDynamicOffsets(bool skinFamily, uint32_t b0,
    uint32_t b1, uint32_t b2, uint32_t b3) noexcept
{
    if (skinFamily)
        return {4u, {b0, b1, b2, b3}};
    return {3u, {b0, b2, b3, 0u}};
}

constexpr DynamicOffsetPack kRigidOffsetGuard =
    packDynamicOffsets(false, 768u, 12288u, 1024u, 1280u);
static_assert(kRigidOffsetGuard.count == 3u &&
        kRigidOffsetGuard.offsets[0] == 768u &&
        kRigidOffsetGuard.offsets[1] == 1024u &&
        kRigidOffsetGuard.offsets[2] == 1280u,
    "rigid dynamic offsets must bind b0, b2, b3 in order without b1");

constexpr DynamicOffsetPack kSkinOffsetGuard =
    packDynamicOffsets(true, 768u, 12288u, 1024u, 1280u);
static_assert(kSkinOffsetGuard.count == 4u &&
        kSkinOffsetGuard.offsets[0] == 768u &&
        kSkinOffsetGuard.offsets[1] == 12288u &&
        kSkinOffsetGuard.offsets[2] == 1024u &&
        kSkinOffsetGuard.offsets[3] == 1280u,
    "skin/hands dynamic offsets must bind b0, b1, b2, b3 in order");

// One static shader module plus its stage description; entry names are the
// real DXC names of the generated modules, never "main". Modules are created
// once into a local handle and published only on success.
template <size_t N>
VkShaderModule createShaderModule(VkDevice device, const uint32_t (&words)[N])
{
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = sizeof(words);
    ci.pCode = words;
    VkShaderModule module = VK_NULL_HANDLE;
    require(vkCreateShaderModule(device, &ci, nullptr, &module),
        "create deferred models shader module");
    return module;
}

VkPipelineShaderStageCreateInfo shaderStage(VkShaderStageFlagBits stageBit,
    VkShaderModule module, const char* entry)
{
    VkPipelineShaderStageCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
    info.stage = stageBit;
    info.module = module;
    info.pName = entry;
    return info;
}

// The b0 DeferredConstants fill, identical on all streams: legacy vp/world/
// previous/id words byte-identical to the DX12 twins (world/previous copied
// bit-exact from the receipt words) plus the lighting-view rotation rows
// (row r xyz from view[r], view[r+4], view[r+8]; w lanes stay zero), also on
// hands, exactly per the DX12 r5_native_live.h hands record.
void fillB0(uint8_t* dst, const float* vp, const uint32_t* worldWords,
    const uint32_t* previousWords, uint32_t id, const float* view)
{
    level_rigid::DeferredConstants b0{};
    std::memcpy(b0.vp, vp, sizeof(b0.vp));
    checkFinite(b0.vp, 16, "Vulkan DeferredModels view projection is not finite");
    std::memcpy(b0.world, worldWords, sizeof(b0.world));
    checkFinite(b0.world, 16, "Vulkan DeferredModels world matrix is not finite");
    std::memcpy(b0.previous, previousWords, sizeof(b0.previous));
    checkFinite(b0.previous, 16, "Vulkan DeferredModels previous matrix is not finite");
    b0.id = id;
    for (uint32_t r = 0; r < 3; ++r)
    {
        b0.viewRotation[r][0] = view[r];
        b0.viewRotation[r][1] = view[r + 4];
        b0.viewRotation[r][2] = view[r + 8];
        b0.viewRotation[r][3] = 0.0f;
    }
    std::memcpy(dst, &b0, sizeof(b0));
}

void fillB2(uint8_t* dst, const vk_game::DeferredModelBinding& binding,
    const float* view, bool hands)
{
    ModelRootConstants b2{};
    // HudFlat is shaded by the Flat path; its pipeline writes gloss 0.
    b2.mode = binding.mode == static_cast<uint32_t>(level_model_surface::Mode::HudFlat)
        ? static_cast<uint32_t>(level_model_surface::Mode::Flat) : binding.mode;
    b2.material = binding.material;
    b2.scale = binding.scale;
    b2.parallax = binding.parallax;
    b2.positive[0] = binding.positive[0];
    b2.positive[1] = binding.positive[1];
    b2.positive[2] = binding.positive[2];
    b2.positive[3] = binding.alphaRef;
    b2.negative[0] = binding.negative[0];
    b2.negative[1] = binding.negative[1];
    b2.negative[2] = binding.negative[2];
    b2.negative[3] = binding.foliageGloss; // zero except ArefFoliage
    if (!hands)
    {
        b2.translation[0] = view[12];
        b2.translation[1] = view[13];
        b2.translation[2] = view[14];
    }
    b2.translation[3] = binding.wetness; // zero except ArefFoliage
    std::memcpy(dst, &b2, sizeof(b2));
}

void fillB3(uint8_t* dst, const vk_game::DeferredModelBinding& binding)
{
    ModelPnConstants b3{};
    static_assert(sizeof(b3.projection) == sizeof(binding.tessProjection),
        "tessProjection must be 16 floats");
    std::memcpy(b3.projection, binding.tessProjection, sizeof(b3.projection));
    b3.factor = level_model_surface::tessFactor(binding.tessLod);
    b3.pad[0] = 0.0f;
    b3.pad[1] = 0.0f;
    b3.pad[2] = 0.0f;
    std::memcpy(dst, &b3, sizeof(b3));
}
} // namespace

struct DeferredModels::State
{
    // Per retired frame slot: the only mutable resources of this class. The
    // caller fences the slot before prepare() touches it, so the uniform
    // refill, the descriptor pool reset and the metadata replacement never
    // race an in-flight submission.
    struct Slot
    {
        explicit Slot(VkDevice owner) : uniforms(owner) {}

        MappedBuffer uniforms; // b0/b2/b3 segments, flushed after fill
        std::vector<DrawMeta> draws[kStreamCount];
        std::vector<VkDescriptorSet> sets[kStreamCount];
        VkBuffer vertexBuffers[kStreamCount] = {}; // caller N6 VBs, this frame
        VkBuffer indexBuffers[kStreamCount] = {}; // caller N6 IBs, this frame
        uint64_t lastSerial = 0;
        bool used = false;
        VkCommandBuffer preparedCmd = VK_NULL_HANDLE;
        uint32_t nextStream = 0; // streams record exactly once, in order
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
    VkSampler sampler = VK_NULL_HANDLE; // borrowed Textures::sampler, never destroyed
    DeferredModelStyle style;
    VkDeviceSize uniformAlignment = 16; // max(16, minUniformBufferOffsetAlignment)
    std::array<Slot, Ui::slotCount> slots;

    // Static resources shared by every record.
    VkDescriptorSetLayout rigidSetLayout = VK_NULL_HANDLE;
    VkDescriptorSetLayout skinSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout rigidLayout = VK_NULL_HANDLE;
    VkPipelineLayout skinLayout = VK_NULL_HANDLE;
    VkDescriptorSetLayout n7RigidSetLayout = VK_NULL_HANDLE;
    VkDescriptorSetLayout n7SkinSetLayout = VK_NULL_HANDLE;
    VkPipelineLayout n7RigidLayout = VK_NULL_HANDLE;
    VkPipelineLayout n7SkinLayout = VK_NULL_HANDLE;
    VkShaderModule n7RigidVsModule = VK_NULL_HANDLE;
    VkShaderModule n7RigidPsModule = VK_NULL_HANDLE;
    VkShaderModule n7SkinVsModule = VK_NULL_HANDLE;
    VkShaderModule n7SkinPsModule = VK_NULL_HANDLE;
    VkPipeline n7RigidTriangle = VK_NULL_HANDLE;
    VkPipeline n7SkinTriangle = VK_NULL_HANDLE;
    VkDescriptorPool pools[Ui::slotCount] = {};
    struct PoolCapacity
    {
        uint32_t sets = 0;
        uint32_t dynamic = 0;
        uint32_t sampled = 0;
        uint32_t sampler = 0;
    };
    PoolCapacity poolCapacity[Ui::slotCount]{};
    VkShaderModule rigidVsModule = VK_NULL_HANDLE;
    VkShaderModule rigidPsModule = VK_NULL_HANDLE;
    VkShaderModule rigidHsModule = VK_NULL_HANDLE;
    VkShaderModule rigidDsModule = VK_NULL_HANDLE;
    VkShaderModule skinVsModule = VK_NULL_HANDLE;
    VkShaderModule skinPsModule = VK_NULL_HANDLE;
    VkShaderModule skinHsModule = VK_NULL_HANDLE;
    VkShaderModule skinDsModule = VK_NULL_HANDLE;
    VkPipeline rigidTriangle = VK_NULL_HANDLE;
    VkPipeline rigidPatch = VK_NULL_HANDLE;
    VkPipeline skinTriangle = VK_NULL_HANDLE;
    VkPipeline skinPatch = VK_NULL_HANDLE;
    VkPipeline skinHudFlat = VK_NULL_HANDLE;

    State(VkPhysicalDevice phys, VkDevice dev, vk_game::Log callback, VkSampler borrowedSampler,
        const DeferredModelStyle& modelStyle)
        : physical(phys), device(dev), log(callback), sampler(borrowedSampler), style(modelStyle),
        slots(makeSlots(dev, std::make_index_sequence<Ui::slotCount>()))
    {
        // Null handles are rejected before any Vulkan call is made with them.
        check(dev != VK_NULL_HANDLE, "Vulkan DeferredModels requires a valid device");
        check(phys != VK_NULL_HANDLE, "Vulkan DeferredModels requires a valid physical device");
        check(borrowedSampler != VK_NULL_HANDLE,
            "Vulkan DeferredModels requires a valid sampler");
        vkGetPhysicalDeviceMemoryProperties(physical, &memoryProperties);
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(physical, &properties);
        uniformAlignment =
            std::max<VkDeviceSize>(16, properties.limits.minUniformBufferOffsetAlignment);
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
        // reference dies (same retirement discipline as the sibling passes).
        destroyAll();
    }

    void destroyAll() noexcept
    {
        if (rigidTriangle)
            vkDestroyPipeline(device, rigidTriangle, nullptr);
        if (rigidPatch)
            vkDestroyPipeline(device, rigidPatch, nullptr);
        if (skinTriangle)
            vkDestroyPipeline(device, skinTriangle, nullptr);
        if (skinPatch)
            vkDestroyPipeline(device, skinPatch, nullptr);
        rigidTriangle = VK_NULL_HANDLE;
        rigidPatch = VK_NULL_HANDLE;
        skinTriangle = VK_NULL_HANDLE;
        skinPatch = VK_NULL_HANDLE;
        for (VkPipeline* pipeline : {&n7RigidTriangle, &n7SkinTriangle, &skinHudFlat})
        {
            if (*pipeline)
                vkDestroyPipeline(device, *pipeline, nullptr);
            *pipeline = VK_NULL_HANDLE;
        }
        for (VkPipelineLayout* layout : {&n7RigidLayout, &n7SkinLayout})
        {
            if (*layout)
                vkDestroyPipelineLayout(device, *layout, nullptr);
            *layout = VK_NULL_HANDLE;
        }
        for (VkDescriptorSetLayout* layout : {&n7RigidSetLayout, &n7SkinSetLayout})
        {
            if (*layout)
                vkDestroyDescriptorSetLayout(device, *layout, nullptr);
            *layout = VK_NULL_HANDLE;
        }
        VkShaderModule* modules[] = {&n7RigidVsModule, &n7RigidPsModule, &n7SkinVsModule, &n7SkinPsModule,
            &rigidVsModule, &rigidPsModule, &rigidHsModule,
            &rigidDsModule, &skinVsModule, &skinPsModule, &skinHsModule, &skinDsModule};
        for (VkShaderModule* module : modules)
        {
            if (*module)
                vkDestroyShaderModule(device, *module, nullptr);
            *module = VK_NULL_HANDLE;
        }
        for (VkDescriptorPool& pool : pools)
        {
            if (pool)
                vkDestroyDescriptorPool(device, pool, nullptr);
            pool = VK_NULL_HANDLE;
        }
        for (PoolCapacity& capacity : poolCapacity)
            capacity = PoolCapacity{};
        if (rigidLayout)
            vkDestroyPipelineLayout(device, rigidLayout, nullptr);
        if (skinLayout)
            vkDestroyPipelineLayout(device, skinLayout, nullptr);
        rigidLayout = VK_NULL_HANDLE;
        skinLayout = VK_NULL_HANDLE;
        if (rigidSetLayout)
            vkDestroyDescriptorSetLayout(device, rigidSetLayout, nullptr);
        if (skinSetLayout)
            vkDestroyDescriptorSetLayout(device, skinSetLayout, nullptr);
        rigidSetLayout = VK_NULL_HANDLE;
        skinSetLayout = VK_NULL_HANDLE;
        for (Slot& slot : slots)
        {
            slot.uniforms.clear();
            for (uint32_t s = 0; s < kStreamCount; ++s)
            {
                slot.draws[s].clear();
                slot.sets[s].clear();
                slot.vertexBuffers[s] = VK_NULL_HANDLE;
                slot.indexBuffers[s] = VK_NULL_HANDLE;
            }
            slot.lastSerial = 0;
            slot.used = false;
            slot.preparedCmd = VK_NULL_HANDLE;
            slot.nextStream = 0;
        }
        // The borrowed sampler is never destroyed here.
        sampler = VK_NULL_HANDLE;
    }

    // M1 (modes 1-9) and N7 (modes 10-12) shift textures and samplers differently.
    static uint32_t textureBinding(bool n7) { return n7 ? 16u : 4u; }
    static uint32_t samplerBinding(bool n7) { return n7 ? 48u : 16u; }

    // Exactly the reflected deferred-model bindings: dynamic constant blocks
    // at 0..3 (b1 skin-only, vertex stage), the six model textures at 4..9
    // and the sampler at 16, one descriptor each.
    VkDescriptorSetLayout makeSetLayout(bool skin, bool n7)
    {
        VkDescriptorSetLayoutBinding bindings[11]{};
        bindings[0] = {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1,
            VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        uint32_t count = 1;
        if (skin)
        {
            bindings[count++] = {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1,
                VK_SHADER_STAGE_VERTEX_BIT, nullptr};
        }
        bindings[count++] = {2, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1,
            VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        bindings[count++] = {3, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1,
            VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT | VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT,
            nullptr};
        for (uint32_t i = 0; i < kModelTextureCount; ++i)
        {
            bindings[count++] = {textureBinding(n7) + i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1,
                VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        }
        bindings[count++] = {samplerBinding(n7), VK_DESCRIPTOR_TYPE_SAMPLER, 1,
            VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        info.bindingCount = count;
        info.pBindings = bindings;
        VkDescriptorSetLayout layout = VK_NULL_HANDLE;
        require(vkCreateDescriptorSetLayout(device, &info, nullptr, &layout),
            "create deferred models descriptor set layout");
        return layout;
    }

    VkPipelineLayout makeLayout(VkDescriptorSetLayout setLayout)
    {
        VkPipelineLayoutCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        info.setLayoutCount = 1;
        info.pSetLayouts = &setLayout;
        VkPipelineLayout layout = VK_NULL_HANDLE;
        require(vkCreatePipelineLayout(device, &info, nullptr, &layout),
            "create deferred models pipeline layout");
        return layout;
    }

    // The deferred-model input layout: legacy slot 0 (24-byte rigid or
    // 48-byte skin vertices) plus the deferred-only slot-1 uv/tangent/
    // binormal elements with stride 32, locations exactly as the pinned
    // reflection places them (rigid 0..4, skin 0..6).
    void makeVertexInput(bool skin, VkVertexInputBindingDescription (&bindings)[2],
        std::array<VkVertexInputAttributeDescription, 7>& attributes,
        uint32_t& attributeCount) const
    {
        if (!skin)
        {
            bindings[0] = {0, sizeof(level_rigid::Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
            bindings[1] = {1, sizeof(level_model_surface::Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
            attributes[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};
            attributes[1] = {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12};
            attributes[2] = {2, 1, VK_FORMAT_R32G32_SFLOAT, 0};
            attributes[3] = {3, 1, VK_FORMAT_R32G32B32_SFLOAT, 8};
            attributes[4] = {4, 1, VK_FORMAT_R32G32B32_SFLOAT, 20};
            attributeCount = 5;
            return;
        }
        bindings[0] = {0, sizeof(level_skin::Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
        bindings[1] = {1, sizeof(level_model_surface::Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
        attributes[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};
        attributes[1] = {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12};
        attributes[2] = {2, 0, VK_FORMAT_R16G16B16A16_UINT, offsetof(level_skin::Vertex, joints)};
        attributes[3] = {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(level_skin::Vertex, weights)};
        attributes[4] = {4, 1, VK_FORMAT_R32G32_SFLOAT, 0};
        attributes[5] = {5, 1, VK_FORMAT_R32G32B32_SFLOAT, 8};
        attributes[6] = {6, 1, VK_FORMAT_R32G32B32_SFLOAT, 20};
        attributeCount = 7;
    }

    // One deferred-model pipeline over the frozen id/albedoGloss/position/
    // depth attachment formats: solid fill, no culling, depth LESS with
    // write, one viewport/scissor as dynamic state (never recorded here),
    // no blending. patch selects the HSModel/DSModel twin with 3-control-
    // point patch lists; triangle keeps the plain VS/PS pair.
    VkPipeline makePipeline(VkPipelineLayout layout, bool skinFamily, bool patch, bool n7 = false,
        bool zeroGloss = false)
    {
        VkVertexInputBindingDescription vertexBindings[2];
        std::array<VkVertexInputAttributeDescription, 7> attributes{};
        uint32_t attributeCount = 0;
        makeVertexInput(skinFamily, vertexBindings, attributes, attributeCount);
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vi.vertexBindingDescriptionCount = 2;
        vi.pVertexBindingDescriptions = vertexBindings;
        vi.vertexAttributeDescriptionCount = attributeCount;
        vi.pVertexAttributeDescriptions = attributes.data();
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = patch ? VK_PRIMITIVE_TOPOLOGY_PATCH_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineTessellationStateCreateInfo tess{VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO};
        tess.patchControlPoints = 3;
        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL;
        rs.cullMode = style.cull;
        rs.frontFace = style.frontFace;
        rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        ds.depthTestEnable = VK_TRUE;
        ds.depthWriteEnable = VK_TRUE;
        ds.depthCompareOp = style.depth;
        VkPipelineColorBlendAttachmentState blends[3]{};
        for (VkPipelineColorBlendAttachmentState& blend : blends)
            blend.colorWriteMask = 15;
        if (zeroGloss)
        {
            // deffer_base_hud_flat in dry weather: colour as written, gloss
            // (albedo alpha) 0. Blending keeps every shader unchanged.
            blends[1].blendEnable = VK_TRUE;
            blends[1].srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
            blends[1].dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
            blends[1].srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
            blends[1].dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        }
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 3;
        cb.pAttachments = blends;
        const VkDynamicState dynamicStates[]{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR,
            VK_DYNAMIC_STATE_CULL_MODE, VK_DYNAMIC_STATE_FRONT_FACE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP};
        VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dyn.dynamicStateCount = 5;
        dyn.pDynamicStates = dynamicStates;
        const VkFormat formats[]{kIdFormat, kAlbedoFormat, kPositionFormat};
        VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rendering.colorAttachmentCount = 3;
        rendering.pColorAttachmentFormats = formats;
        rendering.depthAttachmentFormat = kDepthFormat;

        VkPipelineShaderStageCreateInfo stages[4]{};
        uint32_t stageCount = 0;
        if (skinFamily)
        {
            stages[stageCount++] = shaderStage(VK_SHADER_STAGE_VERTEX_BIT, n7 ? n7SkinVsModule : skinVsModule,
                "VSDeferred");
        }
        else
        {
            stages[stageCount++] = shaderStage(VK_SHADER_STAGE_VERTEX_BIT, n7 ? n7RigidVsModule : rigidVsModule,
                "VSDeferred");
        }
        if (patch)
        {
            if (skinFamily)
            {
                stages[stageCount++] = shaderStage(VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT,
                    skinHsModule, "HSModel");
                stages[stageCount++] = shaderStage(VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT,
                    skinDsModule, "DSModel");
            }
            else
            {
                stages[stageCount++] = shaderStage(VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT,
                    rigidHsModule, "HSModel");
                stages[stageCount++] = shaderStage(VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT,
                    rigidDsModule, "DSModel");
            }
        }
        if (skinFamily)
        {
            stages[stageCount++] = shaderStage(VK_SHADER_STAGE_FRAGMENT_BIT, n7 ? n7SkinPsModule : skinPsModule,
                "PSDeferred");
        }
        else
        {
            stages[stageCount++] = shaderStage(VK_SHADER_STAGE_FRAGMENT_BIT, n7 ? n7RigidPsModule : rigidPsModule,
                "PSDeferred");
        }

        VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rendering};
        ci.stageCount = stageCount;
        ci.pStages = stages;
        ci.pVertexInputState = &vi;
        ci.pInputAssemblyState = &ia;
        ci.pTessellationState = patch ? &tess : nullptr;
        ci.pViewportState = &viewport;
        ci.pRasterizationState = &rs;
        ci.pMultisampleState = &ms;
        ci.pDepthStencilState = &ds;
        ci.pColorBlendState = &cb;
        ci.pDynamicState = &dyn;
        ci.layout = layout;
        VkPipeline pipeline = VK_NULL_HANDLE;
        require(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &pipeline),
            "create deferred models pipeline");
        return pipeline;
    }

    void createStatic()
    {
        rigidSetLayout = makeSetLayout(false, false);
        skinSetLayout = makeSetLayout(true, false);
        n7RigidSetLayout = makeSetLayout(false, true);
        n7SkinSetLayout = makeSetLayout(true, true);
        rigidLayout = makeLayout(rigidSetLayout);
        skinLayout = makeLayout(skinSetLayout);
        n7RigidLayout = makeLayout(n7RigidSetLayout);
        n7SkinLayout = makeLayout(n7SkinSetLayout);
        rigidVsModule = createShaderModule(device, deferred_spv::rigidVSDeferred);
        rigidPsModule = createShaderModule(device, deferred_spv::rigidPSDeferred);
        rigidHsModule = createShaderModule(device, deferred_spv::rigidHSModel);
        rigidDsModule = createShaderModule(device, deferred_spv::rigidDSModel);
        skinVsModule = createShaderModule(device, deferred_spv::skinVSDeferred);
        skinPsModule = createShaderModule(device, deferred_spv::skinPSDeferred);
        skinHsModule = createShaderModule(device, deferred_spv::skinHSModel);
        skinDsModule = createShaderModule(device, deferred_spv::skinDSModel);
        rigidTriangle = makePipeline(rigidLayout, false, false);
        rigidPatch = makePipeline(rigidLayout, false, true);
        skinTriangle = makePipeline(skinLayout, true, false);
        skinPatch = makePipeline(skinLayout, true, true);
        skinHudFlat = makePipeline(skinLayout, true, false, false, !style.hudFlatDefGloss);
        n7RigidVsModule = createShaderModule(device, n7_spv::rigid_VSDeferred);
        n7RigidPsModule = createShaderModule(device, n7_spv::rigid_PSDeferred);
        n7SkinVsModule = createShaderModule(device, n7_spv::skin_VSDeferred);
        n7SkinPsModule = createShaderModule(device, n7_spv::skin_PSDeferred);
        // No PN variants: isPN is false for modes 10-12.
        n7RigidTriangle = makePipeline(n7RigidLayout, false, false, true);
        n7SkinTriangle = makePipeline(n7SkinLayout, true, false, true);
    }

    // Grows (recreating) the slot pool when any descriptor count outgrows
    // the recorded capacity, then resets it: the caller retired the slot,
    // so its previous sets are no longer referenced by any submission.
    // Replacement is created before destroying the old pool so a failure
    // never leaves a dangling handle or loses capacity.
    void ensurePool(uint32_t slotIndex, const PoolCapacity& needed)
    {
        PoolCapacity& have = poolCapacity[slotIndex];
        const bool grow = needed.sets > have.sets || needed.dynamic > have.dynamic ||
            needed.sampled > have.sampled || needed.sampler > have.sampler;
        if (grow)
        {
            const VkDescriptorPoolSize sizes[3]{
                {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, needed.dynamic},
                {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, needed.sampled},
                {VK_DESCRIPTOR_TYPE_SAMPLER, needed.sampler},
            };
            VkDescriptorPoolCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            info.maxSets = needed.sets;
            info.poolSizeCount = 3;
            info.pPoolSizes = sizes;
            VkDescriptorPool replacement = VK_NULL_HANDLE;
            require(vkCreateDescriptorPool(device, &info, nullptr, &replacement),
                "create deferred models descriptor pool");
            if (pools[slotIndex])
                vkDestroyDescriptorPool(device, pools[slotIndex], nullptr);
            pools[slotIndex] = replacement;
            have = needed;
            return;
        }
        require(vkResetDescriptorPool(device, pools[slotIndex], 0),
            "reset deferred models descriptor pool");
    }

    // Fail-closed per-binding consumption guards: a known mode, the replica
    // row count equal to the same-ordinal N6 full vertex count (never a
    // progressive window), exactly the first stageCount() image slots
    // carrying valid packet indices and the sentinel beyond them. The
    // scalar binding words were validated by the assets; only what this
    // class acts on is re-checked here.
    uint32_t checkBinding(const vk_game::DeferredModelBinding& binding,
        uint32_t modelImageCount, uint32_t replicaRows) const
    {
        const uint32_t stages = level_model_surface::stageCount(
            static_cast<level_model_surface::Mode>(binding.mode));
        check(stages != 0, "Vulkan DeferredModels unknown model mode");
        check(modelImageCount != 0, "Vulkan DeferredModels missing model images");
        check(binding.geometryVertexCount == replicaRows,
            "Vulkan DeferredModels binding replica rows differ from the draw vertices");
        for (uint32_t i = 0; i < kModelTextureCount; ++i)
        {
            if (i < stages)
            {
                check(binding.images[i] != vk_game::deferredImageUnused &&
                        binding.images[i] < modelImageCount,
                    "Vulkan DeferredModels stage image index out of range");
            }
            else
            {
                check(binding.images[i] == vk_game::deferredImageUnused,
                    "Vulkan DeferredModels unused stage image must carry the sentinel");
            }
        }
        return stages;
    }

    void prepareRigid(const vkwsi::Frame& frame, const vk_game::FlatScene& scene,
        const vk_game::DeferredPacket& packet, const DeferredModelAssets& assets,
        const Stream& stream, PreparedStream& out) const
    {
        check(scene.rigidCount == packet.rigidCount,
            "Vulkan DeferredModels rigid counts are not aligned");
        out.draws.reserve(packet.rigidCount);
        if (packet.rigidCount == 0)
            return;
        check(scene.vp != nullptr, "Vulkan DeferredModels missing scene view projection");
        checkFinite(scene.vp, 16, "Vulkan DeferredModels scene view projection is not finite");
        for (uint32_t i = 0; i < packet.rigidCount; ++i)
        {
            const vk_game::RigidDraw& src = scene.rigid[i];
            check(src.words[0] == i, "Vulkan DeferredModels rigid receipt ordinal mismatch");
            check(src.words[12] == 0u || src.words[12] == 1u,
                "Vulkan DeferredModels rigid receipt history flag invalid");
            check(src.words[13] == packet.generation,
                "Vulkan DeferredModels rigid receipt generation mismatch");
            check(src.vertices != nullptr && src.vertexCount != 0 &&
                    src.vertexCount <= level_rigid::detail::kMaxVertices,
                "Vulkan DeferredModels invalid rigid vertices");
            check(src.indices != nullptr && src.indexCount != 0,
                "Vulkan DeferredModels invalid rigid indices");
            const uint32_t first = src.words[9];
            const uint32_t count = src.words[10];
            check(count != 0 && count % 3 == 0, "Vulkan DeferredModels invalid rigid index count");
            check(static_cast<uint64_t>(first) + count <= src.indexCount,
                "Vulkan DeferredModels rigid index range exceeds the index buffer");
            const vk_game::DeferredModelBinding& binding = packet.rigid[i];
            const uint32_t stages = checkBinding(binding, packet.modelImageCount, src.vertexCount);
            const Mesh& row = stream.rows[i];
            check(row.vbOffset % 4 == 0, "Vulkan DeferredModels rigid vertex offset is unaligned");
            check(row.ibOffset % 2 == 0, "Vulkan DeferredModels rigid index offset is unaligned");
            DrawMeta draw;
            draw.indexCount = count;
            draw.firstIndex = first;
            draw.vbOffset = row.vbOffset;
            draw.ibOffset = row.ibOffset;
            fillB0(draw.b0, scene.vp, &src.words[14], &src.words[30], kIdHighBitRigid | i,
                packet.view);
            fillB2(draw.b2, binding, packet.view, false);
            fillB3(draw.b3, binding);
            draw.patch =
                level_model_surface::isPN(static_cast<level_model_surface::Mode>(binding.mode));
            draw.hudFlat = binding.mode == static_cast<uint32_t>(level_model_surface::Mode::HudFlat);
            draw.n7 = !draw.hudFlat && binding.mode >= static_cast<uint32_t>(level_model_surface::Mode::FlatDetail);
            const DeferredModelAssets::Replica replica = assets.geometry(frame, 0, i);
            draw.replicaBuffer = replica.buffer;
            draw.replicaOffset = replica.offset;
            for (uint32_t stage = 0; stage < kModelTextureCount; ++stage)
                draw.images[stage] = assets.image(frame,
                    binding.images[stage < stages ? stage : 0]);
            out.draws.push_back(std::move(draw));
        }
    }

    // Skin and hands share the SkinDraw receipt layout (count words[9],
    // first words[8], palettes at words[15]/[31]); hands switch the b0 vp
    // to scene.handsProjection, zero the b2 translation and use the
    // 0xe0000000 id space, while the rotation rows stay the deferred view
    // exactly like the DX12 hands record.
    void prepareSkinLike(const vkwsi::Frame& frame, const vk_game::FlatScene& scene,
        const vk_game::DeferredPacket& packet, const DeferredModelAssets& assets,
        const Stream& stream, bool hands, PreparedStream& out) const
    {
        const uint32_t packetCount = hands ? packet.handCount : packet.skinCount;
        const uint32_t sceneCount = hands ? scene.handCount : scene.skinCount;
        const vk_game::SkinDraw* draws = hands ? scene.hands : scene.skin;
        const vk_game::DeferredModelBinding* bindings = hands ? packet.hands : packet.skin;
        const uint32_t idHighBit = hands ? style.handsIdBase : kIdHighBitSkin;
        const uint32_t streamIndex = hands ? 2u : 1u;
        check(sceneCount == packetCount,
            "Vulkan DeferredModels skin stream counts are not aligned");
        out.draws.reserve(packetCount);
        if (packetCount == 0)
            return;
        const float* projection = scene.vp;
        if (hands)
        {
            check(scene.handsProjection != nullptr,
                "Vulkan DeferredModels missing hands projection");
            projection = scene.handsProjection;
        }
        checkFinite(projection, 16, "Vulkan DeferredModels stream projection is not finite");
        for (uint32_t i = 0; i < packetCount; ++i)
        {
            const vk_game::SkinDraw& src = draws[i];
            check(src.words[0] == i, "Vulkan DeferredModels skin receipt ordinal mismatch");
            check(src.words[11] >= 1u && src.words[11] <= 4u,
                "Vulkan DeferredModels skin influences invalid");
            check(src.words[12] >= 1u && src.words[12] <= level_skin::detail::kMaxBones,
                "Vulkan DeferredModels skin bone count invalid");
            check(src.words[13] == 0u || src.words[13] == 1u,
                "Vulkan DeferredModels skin receipt history flag invalid");
            check(src.words[14] == packet.generation,
                "Vulkan DeferredModels skin receipt generation mismatch");
            check(src.vertices != nullptr && src.vertexCount != 0 &&
                    src.vertexCount <= level_skin::detail::kMaxVertices,
                "Vulkan DeferredModels invalid skin vertices");
            check(src.indices != nullptr && src.indexCount != 0,
                "Vulkan DeferredModels invalid skin indices");
            const uint32_t first = src.words[8];
            const uint32_t count = src.words[9];
            check(count != 0 && count % 3 == 0, "Vulkan DeferredModels invalid skin index count");
            check(static_cast<uint64_t>(first) + count <= src.indexCount,
                "Vulkan DeferredModels skin index range exceeds the index buffer");
            const vk_game::DeferredModelBinding& binding = bindings[i];
            const uint32_t stages = checkBinding(binding, packet.modelImageCount, src.vertexCount);
            const Mesh& row = stream.rows[i];
            check(row.vbOffset % 4 == 0, "Vulkan DeferredModels skin vertex offset is unaligned");
            check(row.ibOffset % 2 == 0, "Vulkan DeferredModels skin index offset is unaligned");
            check(row.paletteOffset <= UINT32_MAX && row.paletteOffset % uniformAlignment == 0,
                "Vulkan DeferredModels palette offset is unaligned or out of range");
            DrawMeta draw;
            draw.indexCount = count;
            draw.firstIndex = first;
            draw.vbOffset = row.vbOffset;
            draw.ibOffset = row.ibOffset;
            draw.b1Offset = static_cast<uint32_t>(row.paletteOffset);
            fillB0(draw.b0, projection, &src.words[15], &src.words[31], idHighBit | i,
                packet.view);
            fillB2(draw.b2, binding, packet.view, hands);
            fillB3(draw.b3, binding);
            draw.patch =
                level_model_surface::isPN(static_cast<level_model_surface::Mode>(binding.mode));
            draw.hudFlat = binding.mode == static_cast<uint32_t>(level_model_surface::Mode::HudFlat);
            draw.n7 = !draw.hudFlat && binding.mode >= static_cast<uint32_t>(level_model_surface::Mode::FlatDetail);
            const DeferredModelAssets::Replica replica = assets.geometry(frame, streamIndex, i);
            draw.replicaBuffer = replica.buffer;
            draw.replicaOffset = replica.offset;
            for (uint32_t stage = 0; stage < kModelTextureCount; ++stage)
                draw.images[stage] = assets.image(frame,
                    binding.images[stage < stages ? stage : 0]);
            out.draws.push_back(std::move(draw));
        }
    }

    // One per-draw descriptor set: the dynamic constant blocks 0..3 (b1
    // palettes on the skin layout only), the six stage images at 4..9 with
    // the stage-0 fallback already resolved, the borrowed sampler at 16.
    void writeDrawSet(VkDescriptorSet set, bool skin, VkBuffer uniformBuffer,
        VkBuffer palettes, const DrawMeta& draw) const
    {
        const VkDescriptorBufferInfo b0Info{uniformBuffer, 0, kB0Bytes};
        const VkDescriptorBufferInfo b1Info{palettes, 0, kB1Bytes};
        const VkDescriptorBufferInfo b2Info{uniformBuffer, 0, kB2Bytes};
        const VkDescriptorBufferInfo b3Info{uniformBuffer, 0, kB3Bytes};
        std::array<VkDescriptorImageInfo, kModelTextureCount> imageInfos{};
        for (uint32_t i = 0; i < kModelTextureCount; ++i)
        {
            imageInfos[i].imageView = draw.images[i];
            imageInfos[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        }
        VkDescriptorImageInfo samplerInfo{};
        samplerInfo.sampler = sampler;
        VkWriteDescriptorSet writes[11]{};
        uint32_t count = 0;
        writes[count] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        writes[count].dstSet = set;
        writes[count].dstBinding = 0;
        writes[count].descriptorCount = 1;
        writes[count].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        writes[count].pBufferInfo = &b0Info;
        ++count;
        if (skin)
        {
            writes[count] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            writes[count].dstSet = set;
            writes[count].dstBinding = 1;
            writes[count].descriptorCount = 1;
            writes[count].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
            writes[count].pBufferInfo = &b1Info;
            ++count;
        }
        writes[count] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        writes[count].dstSet = set;
        writes[count].dstBinding = 2;
        writes[count].descriptorCount = 1;
        writes[count].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        writes[count].pBufferInfo = &b2Info;
        ++count;
        writes[count] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        writes[count].dstSet = set;
        writes[count].dstBinding = 3;
        writes[count].descriptorCount = 1;
        writes[count].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        writes[count].pBufferInfo = &b3Info;
        ++count;
        for (uint32_t i = 0; i < kModelTextureCount; ++i)
        {
            writes[count] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            writes[count].dstSet = set;
            writes[count].dstBinding = textureBinding(draw.n7) + i;
            writes[count].descriptorCount = 1;
            writes[count].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
            writes[count].pImageInfo = &imageInfos[i];
            ++count;
        }
        writes[count] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        writes[count].dstSet = set;
        writes[count].dstBinding = samplerBinding(draw.n7);
        writes[count].descriptorCount = 1;
        writes[count].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        writes[count].pImageInfo = &samplerInfo;
        ++count;
        vkUpdateDescriptorSets(device, count, writes, 0, nullptr);
    }

    void prepare(const vkwsi::Frame& frame, const vk_game::FlatScene& scene,
        const vk_game::DeferredPacket& packet, const DeferredModelAssets& assets,
        const Stream (&streams)[kStreamCount])
    {
        // ---- Validation: nothing mutates before every guard passes. ----
        const VkCommandBuffer cmd = frame.cmd;
        check(cmd != VK_NULL_HANDLE, "Vulkan DeferredModels prepare without a command buffer");
        check(frame.slot < Ui::slotCount, "Vulkan DeferredModels frame slot out of range");
        Slot& slot = slots[frame.slot];
        check(!slot.used || frame.serial > slot.lastSerial,
            "Vulkan DeferredModels serial already consumed by this slot");
        check(packet.generation == scene.generation && scene.generation != 0,
            "Vulkan DeferredModels generation mismatch");
        check(packet.rigidCount <= level_rigid::detail::kMaxDraws &&
                packet.skinCount <= level_skin::detail::kMaxDraws &&
                packet.handCount <= level_skin::detail::kMaxDraws,
            "Vulkan DeferredModels stream draw count exceeds the limit");
        check(packet.rigidCount == 0 || packet.rigid != nullptr,
            "Vulkan DeferredModels missing rigid bindings");
        check(packet.skinCount == 0 || packet.skin != nullptr,
            "Vulkan DeferredModels missing skin bindings");
        check(packet.handCount == 0 || packet.hands != nullptr,
            "Vulkan DeferredModels missing hands bindings");
        check(packet.modelImageCount == 0 || packet.modelImages != nullptr,
            "Vulkan DeferredModels missing model images");
        check(scene.rigidCount == 0 || scene.rigid != nullptr,
            "Vulkan DeferredModels missing rigid draws");
        check(scene.skinCount == 0 || scene.skin != nullptr,
            "Vulkan DeferredModels missing skin draws");
        check(scene.handCount == 0 || scene.hands != nullptr,
            "Vulkan DeferredModels missing hands draws");
        const bool anyDraws =
            packet.rigidCount != 0 || packet.skinCount != 0 || packet.handCount != 0;
        check(!anyDraws || packet.view != nullptr,
            "Vulkan DeferredModels missing deferred view");
        checkFinite(packet.view, anyDraws ? 16u : 0u,
            "Vulkan DeferredModels deferred view is not finite");
        // The borrowed streams line up with the packet counts in ordinal
        // alignment; arrays and buffers are non-null exactly when non-empty.
        // The palette buffer is unused for rigid.
        for (uint32_t s = 0; s < kStreamCount; ++s)
        {
            const uint32_t count = s == 0 ? packet.rigidCount
                : s == 1 ? packet.skinCount : packet.handCount;
            check(streams[s].count == count,
                "Vulkan DeferredModels stream count is not aligned to the packet");
            check(count == 0 || streams[s].rows != nullptr,
                "Vulkan DeferredModels missing stream rows");
            check(count == 0 || streams[s].vb != VK_NULL_HANDLE,
                "Vulkan DeferredModels missing stream vertex buffer");
            check(count == 0 || streams[s].ib != VK_NULL_HANDLE,
                "Vulkan DeferredModels missing stream index buffer");
            check(s == 0 || count == 0 || streams[s].palettes != VK_NULL_HANDLE,
                "Vulkan DeferredModels missing stream palette buffer");
        }

        // Build every stream's metadata into locals first; the assets
        // lookups and every remaining guard throw before the slot mutates.
        std::array<PreparedStream, kStreamCount> prepared{};
        prepareRigid(frame, scene, packet, assets, streams[0], prepared[0]);
        prepareSkinLike(frame, scene, packet, assets, streams[1], false, prepared[1]);
        prepareSkinLike(frame, scene, packet, assets, streams[2], true, prepared[2]);
        PoolCapacity needed{};
        VkDeviceSize uniformBytes = 0;
        for (uint32_t s = 0; s < kStreamCount; ++s)
        {
            const size_t count = prepared[s].draws.size();
            needed.sets += static_cast<uint32_t>(count);
            needed.dynamic += (s == 0 ? 3u : 4u) * static_cast<uint32_t>(count);
            needed.sampled += kModelTextureCount * static_cast<uint32_t>(count);
            needed.sampler += static_cast<uint32_t>(count);
            for (size_t i = 0; i < count; ++i)
            {
                uniformBytes = alignUp(uniformBytes + kB0Bytes, uniformAlignment);
                uniformBytes = alignUp(uniformBytes + kB2Bytes, uniformAlignment);
                uniformBytes = alignUp(uniformBytes + kB3Bytes, uniformAlignment);
            }
        }
        check(uniformBytes <= VkDeviceSize{UINT32_MAX},
            "Vulkan DeferredModels uniform offsets exceed 32-bit dynamic offsets");

        // ---- Mutation starts here (invalidate prior prepared state first). ----
        slot.preparedCmd = VK_NULL_HANDLE;
        slot.nextStream = 0;
        for (uint32_t s = 0; s < kStreamCount; ++s)
        {
            slot.draws[s].clear();
            slot.sets[s].clear();
            slot.vertexBuffers[s] = VK_NULL_HANDLE;
            slot.indexBuffers[s] = VK_NULL_HANDLE;
        }

        if (uniformBytes != 0)
        {
            slot.uniforms.ensure(memoryProperties, uniformBytes,
                VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
            check(slot.uniforms.mapped != nullptr, "invalid deferred models uniform mapping");
            uint8_t* uniforms = slot.uniforms.mapped;
            VkDeviceSize cursor = 0;
            for (uint32_t s = 0; s < kStreamCount; ++s)
            {
                for (DrawMeta& draw : prepared[s].draws)
                {
                    cursor = alignUp(cursor, uniformAlignment);
                    draw.b0Offset = static_cast<uint32_t>(cursor);
                    std::memcpy(uniforms + cursor, draw.b0, kB0Bytes);
                    cursor = alignUp(cursor + kB0Bytes, uniformAlignment);
                    draw.b2Offset = static_cast<uint32_t>(cursor);
                    std::memcpy(uniforms + cursor, draw.b2, kB2Bytes);
                    cursor = alignUp(cursor + kB2Bytes, uniformAlignment);
                    draw.b3Offset = static_cast<uint32_t>(cursor);
                    std::memcpy(uniforms + cursor, draw.b3, kB3Bytes);
                    cursor = alignUp(cursor + kB3Bytes, uniformAlignment);
                }
            }
            slot.uniforms.flush();
        }

        if (needed.sets != 0)
        {
            ensurePool(frame.slot, needed);
            std::vector<VkDescriptorSetLayout> layouts;
            std::vector<VkDescriptorSet> allocated;
            layouts.reserve(needed.sets);
            for (uint32_t s = 0; s < kStreamCount; ++s)
            {
                for (const DrawMeta& draw : prepared[s].draws)
                    layouts.push_back(s == 0 ? (draw.n7 ? n7RigidSetLayout : rigidSetLayout)
                                             : (draw.n7 ? n7SkinSetLayout : skinSetLayout));
            }
            allocated.resize(needed.sets);
            VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            allocate.descriptorPool = pools[frame.slot];
            allocate.descriptorSetCount = needed.sets;
            allocate.pSetLayouts = layouts.data();
            require(vkAllocateDescriptorSets(device, &allocate, allocated.data()),
                "allocate deferred models descriptor sets");
            size_t next = 0;
            for (uint32_t s = 0; s < kStreamCount; ++s)
            {
                const size_t count = prepared[s].draws.size();
                const bool skin = s != 0;
                const VkBuffer palettes = streams[s].palettes;
                slot.sets[s].assign(allocated.begin() + static_cast<std::ptrdiff_t>(next),
                    allocated.begin() + static_cast<std::ptrdiff_t>(next + count));
                for (size_t i = 0; i < count; ++i)
                {
                    check(slot.sets[s][i] != VK_NULL_HANDLE,
                        "deferred models descriptor set allocation gap");
                    writeDrawSet(slot.sets[s][i], skin, slot.uniforms.buffer, palettes,
                        prepared[s].draws[i]);
                }
                next += count;
            }
        }

        // Commit the validated metadata: record() can only issue what was
        // resolved here.
        for (uint32_t s = 0; s < kStreamCount; ++s)
        {
            slot.draws[s] = std::move(prepared[s].draws);
            slot.vertexBuffers[s] = streams[s].vb;
            slot.indexBuffers[s] = streams[s].ib;
            if (needed.sets == 0)
                slot.sets[s].clear();
        }
        slot.lastSerial = frame.serial;
        slot.used = true;
        slot.preparedCmd = cmd;
        slot.nextStream = 0;
        if (log && vk_frame_log::on())
        {
            log("R5VK deferred models prepared slot=%u serial=%llu rigid=%u skin=%u hands=%u",
                frame.slot, static_cast<unsigned long long>(frame.serial),
                static_cast<uint32_t>(slot.draws[0].size()),
                static_cast<uint32_t>(slot.draws[1].size()),
                static_cast<uint32_t>(slot.draws[2].size()));
        }
    }

    void record(const vkwsi::Frame& frame, uint32_t stream)
    {
        const VkCommandBuffer cmd = frame.cmd;
        check(cmd != VK_NULL_HANDLE, "Vulkan DeferredModels record without a command buffer");
        check(frame.slot < Ui::slotCount, "Vulkan DeferredModels frame slot out of range");
        check(stream < kStreamCount, "Vulkan DeferredModels stream out of range");
        Slot& slot = slots[frame.slot];
        check(slot.used && slot.lastSerial == frame.serial,
            "Vulkan DeferredModels record without a prepare for this serial+slot");
        check(slot.preparedCmd == cmd,
            "Vulkan DeferredModels record command buffer differs from the prepared one");
        check(slot.nextStream == stream,
            "Vulkan DeferredModels streams must record exactly once each in order 0..2");
        const bool skinFamily = stream != 0;
        const VkPipelineLayout layout = skinFamily ? skinLayout : rigidLayout;
        const VkPipeline triangle = skinFamily ? skinTriangle : rigidTriangle;
        const VkPipeline patch = skinFamily ? skinPatch : rigidPatch;
        VkPipeline current = VK_NULL_HANDLE;
        const size_t count = slot.draws[stream].size();
        for (size_t i = 0; i < count; ++i)
        {
            const DrawMeta& draw = slot.draws[stream][i];
            const VkPipeline pipeline = draw.n7 ? (skinFamily ? n7SkinTriangle : n7RigidTriangle)
                : draw.hudFlat              ? skinHudFlat
                : draw.patch                ? patch
                                            : triangle;
            if (pipeline != current)
            {
                vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
                current = pipeline;
            }
            VkDescriptorSet set = slot.sets[stream][i];
            check(set != VK_NULL_HANDLE, "invalid deferred models descriptor set");
            const DynamicOffsetPack dynamicOffsets = packDynamicOffsets(
                skinFamily, draw.b0Offset, draw.b1Offset, draw.b2Offset, draw.b3Offset);
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                draw.n7 ? (skinFamily ? n7SkinLayout : n7RigidLayout) : layout, 0, 1, &set,
                dynamicOffsets.count, dynamicOffsets.offsets);
            const VkBuffer buffers[2] = {slot.vertexBuffers[stream], draw.replicaBuffer};
            const VkDeviceSize offsets[2] = {draw.vbOffset, draw.replicaOffset};
            vkCmdBindVertexBuffers(cmd, 0, 2, buffers, offsets);
            vkCmdBindIndexBuffer(cmd, slot.indexBuffers[stream], draw.ibOffset,
                VK_INDEX_TYPE_UINT16);
            vkCmdDrawIndexed(cmd, draw.indexCount, 1, draw.firstIndex, 0, 0);
        }
        slot.nextStream = stream + 1;
    }
};

DeferredModels::DeferredModels(VkPhysicalDevice physical, VkDevice device, vk_game::Log log,
    VkSampler sampler, const DeferredModelStyle& style)
    : state_(std::make_unique<State>(physical, device, log, sampler, style))
{
}

DeferredModels::~DeferredModels() = default;

void DeferredModels::prepare(const vkwsi::Frame& frame, const vk_game::FlatScene& scene,
    const vk_game::DeferredPacket& packet, const DeferredModelAssets& assets,
    const Stream (&streams)[3])
{
    state_->prepare(frame, scene, packet, assets, streams);
}

void DeferredModels::record(const vkwsi::Frame& frame, uint32_t stream, bool r4State)
{
    if (frame.cmd)
    {
        const DeferredModelStyle& style = state_->style;
        vkCmdSetCullMode(frame.cmd, r4State ? VK_CULL_MODE_BACK_BIT : style.cull);
        vkCmdSetFrontFace(frame.cmd, r4State ? VK_FRONT_FACE_CLOCKWISE : style.frontFace);
        vkCmdSetDepthCompareOp(frame.cmd, r4State ? VK_COMPARE_OP_LESS_OR_EQUAL : style.depth);
    }
    state_->record(frame, stream);
}

} // namespace gamevk
