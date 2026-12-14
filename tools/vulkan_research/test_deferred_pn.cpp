// N7.1 M1 deferred PN tessellation offscreen harness by GLM 5.3 Flash (Z.ai, T3 Code), 14 December 2026.
// N7.1 M1 fixes and audit by Gemini 4 Hydrogen (Medium), December 2026.
// N7.1 Patch 3 maintenance4 gate checks by GLM 5.3 Flash (Z.ai), 14 December 2026.
// CPU-built only; the binary exercises a real Vulkan device but must never be
// launched from automation: run it manually under the shared test lock with
// the Khronos validation layer (core + synchronization validation) available.
//
// Exercises the actual compiled game_deferred_spv.h modules rigidVSDeferred +
// rigidHSModel + rigidDSModel + rigidPSDeferred and the skin variants through
// real tessellated dynamic-rendering draws, using the real model input ABI:
// slot 0 (POSITION0/NORMAL0 plus BLENDINDICES0/BLENDWEIGHT0 on skin) and the
// deferred-only slot 1, stride 32 (TEXCOORD0 float2 @0, TANGENT0 float3 @8,
// BINORMAL0 float3 @20). The synthetic PN patch carries three finite control
// points with distinct, non-flat normals, the viewport has the existing full
// negative height (no shader Y flip) and rasterization culls nothing.
//
// Independent validation is done on fence-waited readback of all four planes
// (ID R32_UINT, albedo RGBA8_UNORM, position RGBA16F, depth D32_SFLOAT):
//   - factor 1 (flat corners) and curved subdivisions 3, 4, 5, 6, 7, 8;
//   - the shader clamp makes factor 3 behave exactly as 4 and factors 5, 6, 7
//     exactly as 8 (PnFactorMapping 1..7 -> 1, 2, 4, 4, 8, 8, 8 from
//     compile_deferred.py): full byte equality of all four planes is required
//     for 3 vs 4 and 5/6/7 vs 8. Factor 8 is only the internal expected value
//     for those equality checks and never a production factor input;
//   - the hull back-face cull (the four -1.0f cull factors kept by the PN
//     conversion) is verified on a suitable case: a camera-away patch inside
//     the frustum must submit no coverage at all, while the same patch with
//     camera-facing normals covers;
//   - negative controls prove the checks: factor 4 and factor 8 planes must
//     differ, factor 1 and factor 8 planes must differ, one tampered pixel
//     must fail the byte comparison, and the injected synthetic validation
//     message must move the error counter.
//
// Validation callback counters are checked and nothing is suppressed: the
// run fails on any error or warning except the one injected negative control.
//
// Shader contracts (bindings, entry names, layouts) follow
// tools/renderer_research/nativevk/game/compile_deferred.py CONTRACTS:
// set 0 keeps constant buffers at bindings 0-3, model textures t0..t5 at
// bindings 4..9 and the s0 sampler at binding 16 (-fvk-t-shift 4 0
// -fvk-s-shift 16 0). Rigid/skin deferred constant blocks are 256 bytes and
// the PN block (b3) is 80 bytes. Matrix payloads keep the row-major byte
// order the engine fills on the DX12 side for these blocks.
//
// Shader sources keep their original authors: the imported DX12 N7 M1 headers
// by Muse Spark 1.3 (T3 Code harness); the SPIR-V build contract and the PN
// prototype conversion follow docs/renderer/vulkan/N7.md by GPT-6.3 Astra
// (Codex) and compile_deferred.py by GLM 5.3 Flash (Z.ai).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include "vkwsi_context.h"
#include "game_deferred_spv.h"

#include <vulkan/vk_enum_string_helper.h>

#include "level_rigid_shader.h"
#include "level_skin_shader.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

constexpr std::uint32_t kWidth = 96;
constexpr std::uint32_t kHeight = 96;
constexpr std::uint64_t kFenceTimeoutNs = 5000000000ull;
constexpr std::uint32_t kDrawId = 0x4E71u;
constexpr float kNear = 1.0f;
constexpr float kFar = 40.0f;
constexpr float kViewZ = 6.0f;       // world translate puts the patch at view z = 6 (forward)
constexpr float kCotHalfFov = 1.0f;  // 90 degrees vertical fov, aspect 1

// CPU mirrors of the embedded constant blocks (byte layouts follow
// compile_deferred.py CONTRACTS and the level_*_shader.h C++ mirrors).
struct LevelModelConstantsCpu
{
    std::uint32_t modelMode;      // 1 = Flat
    float modelMaterial;          // 0.5 -> material code 11
    float modelScale;
    float modelParallax;
    float modelPositive[4];       // xyz hemi datum, w = alphaRef (unused in Flat)
    float modelNegative[4];
    float modelTranslation[4];
};
static_assert(sizeof(LevelModelConstantsCpu) == 64, "LevelModelConstants must be 64 bytes");

struct LevelModelPnCpu
{
    float pnProjection[16];       // row-major view->clip projection
    float pnFactor;
    float pnPad[3];
};
static_assert(sizeof(LevelModelPnCpu) == 80, "LevelModelPN must be 80 bytes");

// Projection rows (X-Ray build_projection convention: clip.w = view z, y up,
// row-major bytes exactly as the engine fills vp/pnProjection).
void fillProjection(float out[16])
{
    out[0] = kCotHalfFov; out[1] = 0.0f; out[2] = 0.0f; out[3] = 0.0f;
    out[4] = 0.0f; out[5] = kCotHalfFov; out[6] = 0.0f; out[7] = 0.0f;
    out[8] = 0.0f; out[9] = 0.0f; out[10] = kFar / (kFar - kNear); out[11] = 1.0f;
    out[12] = 0.0f; out[13] = 0.0f; out[14] = -kNear * kFar / (kFar - kNear); out[15] = 0.0f;
}

void fillWorldTranslate(float out[16])
{
    out[0] = 1.0f; out[1] = 0.0f; out[2] = 0.0f; out[3] = 0.0f;
    out[4] = 0.0f; out[5] = 1.0f; out[6] = 0.0f; out[7] = 0.0f;
    out[8] = 0.0f; out[9] = 0.0f; out[10] = 1.0f; out[11] = 0.0f;
    out[12] = 0.0f; out[13] = 0.0f; out[14] = kViewZ; out[15] = 1.0f;
}

void fillIdentityRotation(float rows[3][4])
{
    rows[0][0] = 1.0f; rows[0][1] = 0.0f; rows[0][2] = 0.0f; rows[0][3] = 0.0f;
    rows[1][0] = 0.0f; rows[1][1] = 1.0f; rows[1][2] = 0.0f; rows[1][3] = 0.0f;
    rows[2][0] = 0.0f; rows[2][1] = 0.0f; rows[2][2] = 1.0f; rows[2][3] = 0.0f;
}

// Synthetic patch: three finite control points, distinct non-flat corner
// normals. n2 has negative view z so the hull cull gate can never fire on the
// visible runs; the cull run flips all normals to camera-away (+z) instead.
struct CornerInput
{
    float position[3];
    float normal[3];
};
constexpr CornerInput kCorners[3] = {
    {{-2.3f, 0.7f, 0.0f}, {-0.25158f, -0.15095f, 0.95599f}},  // normalized(-0.25,-0.15,0.95)
    {{2.4f, 0.6f, 0.0f}, {0.49237f, -0.86165f, 0.12309f}},    // normalized(0.2,-0.35,0.05)
    {{-0.4f, 3.5f, 0.0f}, {-0.04321f, 0.60497f, -0.79509f}},  // normalized(-0.05,0.7,-0.92)
};
constexpr CornerInput kCullCorners[3] = {
    {{-2.3f, 0.7f, 0.0f}, {0.0f, 0.0f, 1.0f}},
    {{2.4f, 0.6f, 0.0f}, {0.0f, 0.0f, 1.0f}},
    {{-0.4f, 3.5f, 0.0f}, {0.0f, 0.0f, 1.0f}},
};
// Deferred-only second stream (slot 1, stride 32): uv @0, tangent @8, binormal @20.
struct StreamInput
{
    float uv[2];
    float tangent[3];
    float binormal[3];
};
constexpr StreamInput kStream[3] = {
    {{0.1f, 0.2f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
    {{0.8f, 0.3f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
    {{0.4f, 0.9f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
};

// Skin slot 0 vertex: position, normal, uint4 joints, float4 weights.
struct SkinSlot0
{
    float position[3];
    float normal[3];
    std::uint32_t joints[4];
    float weights[4];
};
static_assert(sizeof(SkinSlot0) == 56, "skin slot 0 stride must be 56 bytes");

// IEEE 754 binary16 -> float for position-plane checks.
float floatFromHalf(std::uint16_t h)
{
    const std::uint32_t sign = static_cast<std::uint32_t>(h & 0x8000u) << 16;
    const std::uint32_t rest = h & 0x7FFFu;
    if (rest >= 0x7C00u)
    {
        const std::uint32_t infNan = (rest == 0x7C00u) ? 0x7F800000u : 0x7FC00000u;
        const std::uint32_t bits = sign | infNan;
        float out = 0.0f;
        std::memcpy(&out, &bits, sizeof(out));
        return out;
    }
    if (rest >= 0x0400u)
    {
        const std::uint32_t bits = sign | ((rest + 0x1C000u) << 13);
        float out = 0.0f;
        std::memcpy(&out, &bits, sizeof(out));
        return out;
    }
    const float subnormal = static_cast<float>(rest) * (1.0f / 16777216.0f);  // 2^-24
    return (h & 0x8000u) != 0 ? -subnormal : subnormal;
}

// Octahedral decode, exact mirror of level_gbuffer::DecodeNormal.
void decodeNormal(const std::uint8_t pixel[8], float out[3])
{
    const std::uint16_t hx = static_cast<std::uint16_t>(static_cast<unsigned>(pixel[0]) | (static_cast<unsigned>(pixel[1]) << 8));
    const std::uint16_t hy = static_cast<std::uint16_t>(static_cast<unsigned>(pixel[2]) | (static_cast<unsigned>(pixel[3]) << 8));
    const float fx = floatFromHalf(hx) * 2.0f - 1.0f;
    const float fy = floatFromHalf(hy) * 2.0f - 1.0f;
    const float az = 1.0f - std::fabs(fx) - std::fabs(fy);
    const float t = az < 0.0f ? (-az > 1.0f ? 1.0f : -az) : 0.0f;
    const float nx = fx + ((fx >= 0.0f) ? -t : t);
    const float ny = fy + ((fy >= 0.0f) ? -t : t);
    const float lenSq = nx * nx + ny * ny + az * az;
    const float inv = 1.0f / std::sqrt(lenSq);
    out[0] = nx * inv;
    out[1] = ny * inv;
    out[2] = az * inv;
}

// FNV-1a 64 bit plane digest.
std::uint64_t digest(const std::vector<std::uint8_t>& bytes)
{
    std::uint64_t hash = 14695981039346656037ull;
    for (const std::uint8_t b : bytes)
    {
        hash ^= b;
        hash *= 1099511628211ull;
    }
    return hash;
}

void vkRequire(VkResult result, const char* what)
{
    if (result != VK_SUCCESS)
        throw std::runtime_error(std::string(what) + " failed: " + string_VkResult(result));
}

// RAII helpers; every resource is created on ctx.device and destroyed in
// reverse order by PnHarness::destroy().
struct PlaneTarget
{
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
};

struct HostBuffer
{
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* mapped = nullptr;
};

std::uint32_t findMemory(vkwsi::Context& ctx, std::uint32_t typeBits, VkMemoryPropertyFlags wanted)
{
    VkPhysicalDeviceMemoryProperties props{};
    vkGetPhysicalDeviceMemoryProperties(ctx.physical, &props);
    for (std::uint32_t i = 0; i < props.memoryTypeCount; ++i)
    {
        const bool typeOk = (typeBits & (1u << i)) != 0;
        const bool flagsOk = (props.memoryTypes[i].propertyFlags & wanted) == wanted;
        if (typeOk && flagsOk)
            return i;
    }
    throw std::runtime_error("no matching Vulkan memory type");
}

PlaneTarget makeColorTarget(vkwsi::Context& ctx, VkFormat format, VkImageUsageFlags extraUsage)
{
    PlaneTarget target;
    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.imageType = VK_IMAGE_TYPE_2D;
    ici.format = format;
    ici.extent = {kWidth, kHeight, 1};
    ici.mipLevels = 1;
    ici.arrayLayers = 1;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | extraUsage;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    vkRequire(vkCreateImage(ctx.device, &ici, nullptr, &target.image), "vkCreateImage");
    VkMemoryRequirements req{};
    vkGetImageMemoryRequirements(ctx.device, target.image, &req);
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = findMemory(ctx, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    vkRequire(vkAllocateMemory(ctx.device, &mai, nullptr, &target.memory), "vkAllocateMemory(color)");
    vkRequire(vkBindImageMemory(ctx.device, target.image, target.memory, 0), "vkBindImageMemory");
    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = target.image;
    vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vci.format = format;
    vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkRequire(vkCreateImageView(ctx.device, &vci, nullptr, &target.view), "vkCreateImageView");
    return target;
}

HostBuffer makeHostBuffer(vkwsi::Context& ctx, VkDeviceSize bytes, VkBufferUsageFlags usage)
{
    HostBuffer out;
    VkBufferCreateInfo bci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bci.size = bytes;
    bci.usage = usage;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    vkRequire(vkCreateBuffer(ctx.device, &bci, nullptr, &out.buffer), "vkCreateBuffer");
    VkMemoryRequirements req{};
    vkGetBufferMemoryRequirements(ctx.device, out.buffer, &req);
    VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    mai.allocationSize = req.size;
    mai.memoryTypeIndex = findMemory(ctx, req.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    vkRequire(vkAllocateMemory(ctx.device, &mai, nullptr, &out.memory), "vkAllocateMemory(buffer)");
    vkRequire(vkBindBufferMemory(ctx.device, out.buffer, out.memory, 0), "vkBindBufferMemory");
    vkRequire(vkMapMemory(ctx.device, out.memory, 0, bytes, 0, &out.mapped), "vkMapMemory");
    return out;
}

// One tessellated deferred draw per run: VS + HS + DS + FS pipeline over one
// 3-control-point patch, three color planes plus depth, then fence-waited
// readback of all four planes.
struct RunResult
{
    std::vector<std::uint8_t> id;       // R32_UINT
    std::vector<std::uint8_t> albedo;   // RGBA8_UNORM
    std::vector<std::uint8_t> position; // RGBA16F
    std::vector<std::uint8_t> depth;    // D32_SFLOAT
    std::uint64_t digests[4] = {0, 0, 0, 0};
    std::uint32_t covered = 0;
};

class PnHarness
{
public:
    explicit PnHarness(vkwsi::Context& ctx) : ctx_(ctx)
    {
        try
        {
            init();
        }
        catch (...)
        {
            destroy();
            throw;
        }
    }
    ~PnHarness() { destroy(); }
    PnHarness(const PnHarness&) = delete;
    PnHarness& operator=(const PnHarness&) = delete;

    RunResult run(bool skin, float pnFactor, bool cullNormals);

    void destroy();

private:
    void init();
    VkPipeline makeTessPipeline(VkShaderModule vs, VkShaderModule hs, VkShaderModule ds, VkShaderModule fs,
        std::uint32_t slot0Stride, const VkVertexInputAttributeDescription* attrs, std::uint32_t attrCount);
    void uploadBaseResources();
    void recordAndSubmit(const std::function<void(VkCommandBuffer)>& record);

    vkwsi::Context& ctx_;
    PlaneTarget idTarget_, albedoTarget_, positionTarget_;
    PlaneTarget depthTarget_;
    PlaneTarget texture_;                 // 1x1 RGBA8 model t0 stand-in
    HostBuffer textureStage_;
    HostBuffer stageId_, stageAlbedo_, stagePosition_, stageDepth_;
    HostBuffer cb0_, cb1_, cb2_, cb3_;    // bindings 0..3
    HostBuffer vertexRigidSlot0_, vertexSkinSlot0_, vertexSlot1_;
    VkSampler sampler_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout setLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet set_ = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
    std::array<VkShaderModule, 8> modules_{};  // rigid VS/HS/DS/FS then skin VS/HS/DS/FS
    VkPipeline rigidPipeline_ = VK_NULL_HANDLE;
    VkPipeline skinPipeline_ = VK_NULL_HANDLE;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd_ = VK_NULL_HANDLE;
    VkFence fence_ = VK_NULL_HANDLE;
};

void PnHarness::init()
{
    // Format capabilities for the four planes (attachment + transfer-src use).
    const VkFormat needed[4] = {VK_FORMAT_R32_UINT, VK_FORMAT_R8G8B8A8_UNORM,
                                VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_D32_SFLOAT};
    for (const VkFormat format : needed)
    {
        VkFormatProperties props{};
        vkGetPhysicalDeviceFormatProperties(ctx_.physical, format, &props);
        const bool color = (props.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) != 0;
        const bool transfer = (props.optimalTilingFeatures & VK_FORMAT_FEATURE_TRANSFER_SRC_BIT) != 0;
        const bool depth = (props.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0;
        if (!transfer || (format == VK_FORMAT_D32_SFLOAT ? !depth : !color))
            throw std::runtime_error("format capability missing for the deferred planes");
    }

    idTarget_ = makeColorTarget(ctx_, VK_FORMAT_R32_UINT, 0);
    albedoTarget_ = makeColorTarget(ctx_, VK_FORMAT_R8G8B8A8_UNORM, 0);
    positionTarget_ = makeColorTarget(ctx_, VK_FORMAT_R16G16B16A16_SFLOAT, 0);
    {
        VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = VK_FORMAT_D32_SFLOAT;
        ici.extent = {kWidth, kHeight, 1};
        ici.mipLevels = 1;
        ici.arrayLayers = 1;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        vkRequire(vkCreateImage(ctx_.device, &ici, nullptr, &depthTarget_.image), "vkCreateImage(depth)");
        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(ctx_.device, depthTarget_.image, &req);
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.allocationSize = req.size;
        mai.memoryTypeIndex = findMemory(ctx_, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        vkRequire(vkAllocateMemory(ctx_.device, &mai, nullptr, &depthTarget_.memory), "vkAllocateMemory(depth)");
        vkRequire(vkBindImageMemory(ctx_.device, depthTarget_.image, depthTarget_.memory, 0), "vkBindImageMemory(depth)");
        VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vci.image = depthTarget_.image;
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = VK_FORMAT_D32_SFLOAT;
        vci.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        vkRequire(vkCreateImageView(ctx_.device, &vci, nullptr, &depthTarget_.view), "vkCreateImageView(depth)");
    }

    const VkDeviceSize pixelBytes = static_cast<VkDeviceSize>(kWidth) * kHeight;
    stageId_ = makeHostBuffer(ctx_, pixelBytes * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    stageAlbedo_ = makeHostBuffer(ctx_, pixelBytes * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    stagePosition_ = makeHostBuffer(ctx_, pixelBytes * 8, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    stageDepth_ = makeHostBuffer(ctx_, pixelBytes * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT);

    cb0_ = makeHostBuffer(ctx_, sizeof(level_rigid::DeferredConstants), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    cb1_ = makeHostBuffer(ctx_, sizeof(level_skin::Palettes), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    cb2_ = makeHostBuffer(ctx_, sizeof(LevelModelConstantsCpu), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    cb3_ = makeHostBuffer(ctx_, sizeof(LevelModelPnCpu), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    vertexRigidSlot0_ = makeHostBuffer(ctx_, sizeof(CornerInput) * 3, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    vertexSkinSlot0_ = makeHostBuffer(ctx_, sizeof(SkinSlot0) * 3, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    vertexSlot1_ = makeHostBuffer(ctx_, sizeof(StreamInput) * 3, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);

    // Fill the per-family constant payloads once; only b3 changes per run.
    {
        auto& rigid = *static_cast<level_rigid::DeferredConstants*>(cb0_.mapped);
        fillProjection(rigid.vp);
        fillWorldTranslate(rigid.world);
        fillWorldTranslate(rigid.previous);
        rigid.id = kDrawId;
        rigid.pad[0] = 0;
        rigid.pad[1] = 0;
        rigid.pad[2] = 0;
        fillIdentityRotation(rigid.viewRotation);
    }
    {
        auto& palettes = *static_cast<level_skin::Palettes*>(cb1_.mapped);
        for (std::size_t bone = 0; bone < 128; ++bone)
        {
            const bool bone1 = bone == 1;  // one real rotation, everything else identity
            const float c = bone1 ? 0.764842187f : 1.0f;  // cos(0.7)
            const float s = bone1 ? 0.644217687f : 0.0f;  // sin(0.7)
            const float rows[3][4] = {
                {c, s, 0.0f, 0.0f},
                {-s, c, 0.0f, 0.0f},
                {0.0f, 0.0f, 1.0f, 0.0f},
            };
            for (std::size_t row = 0; row < 3; ++row)
                for (std::size_t col = 0; col < 4; ++col)
                {
                    palettes.current[bone].rows[row * 4 + col] = rows[row][col];
                    palettes.previous[bone].rows[row * 4 + col] = rows[row][col];
                }
        }
    }
    {
        auto& model = *static_cast<LevelModelConstantsCpu*>(cb2_.mapped);
        model.modelMode = 1u;  // Flat: raw t0 albedo, no parallax, no cutout
        model.modelMaterial = 0.5f;
        model.modelScale = 0.0f;
        model.modelParallax = 0.0f;
        model.modelPositive[0] = 0.25f; model.modelPositive[1] = 0.25f;
        model.modelPositive[2] = 0.25f; model.modelPositive[3] = 0.0f;
        model.modelNegative[0] = 0.25f; model.modelNegative[1] = 0.25f;
        model.modelNegative[2] = 0.25f; model.modelNegative[3] = 0.0f;
        model.modelTranslation[0] = 0.0f; model.modelTranslation[1] = 0.0f;
        model.modelTranslation[2] = 0.0f; model.modelTranslation[3] = 0.0f;
    }
    {
        auto* rigid0 = static_cast<CornerInput*>(vertexRigidSlot0_.mapped);
        for (std::uint32_t i = 0; i < 3; ++i)
            rigid0[i] = kCorners[i];
        auto* skin0 = static_cast<SkinSlot0*>(vertexSkinSlot0_.mapped);
        for (std::uint32_t i = 0; i < 3; ++i)
        {
            skin0[i].position[0] = kCorners[i].position[0];
            skin0[i].position[1] = kCorners[i].position[1];
            skin0[i].position[2] = kCorners[i].position[2];
            skin0[i].normal[0] = kCorners[i].normal[0];
            skin0[i].normal[1] = kCorners[i].normal[1];
            skin0[i].normal[2] = kCorners[i].normal[2];
            skin0[i].joints[0] = 0u; skin0[i].joints[1] = 1u;
            skin0[i].joints[2] = 0u; skin0[i].joints[3] = 0u;
            skin0[i].weights[0] = 0.5f; skin0[i].weights[1] = 0.5f;
            skin0[i].weights[2] = 0.0f; skin0[i].weights[3] = 0.0f;
        }
        auto* stream = static_cast<StreamInput*>(vertexSlot1_.mapped);
        for (std::uint32_t i = 0; i < 3; ++i)
            stream[i] = kStream[i];
    }

    // 1x1 RGBA8 stand-in for model t0: albedo texel (64,128,191,255).
    {
        VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = VK_FORMAT_R8G8B8A8_UNORM;
        ici.extent = {1, 1, 1};
        ici.mipLevels = 1;
        ici.arrayLayers = 1;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        vkRequire(vkCreateImage(ctx_.device, &ici, nullptr, &texture_.image), "vkCreateImage(texture)");
        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(ctx_.device, texture_.image, &req);
        VkMemoryAllocateInfo mai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        mai.allocationSize = req.size;
        mai.memoryTypeIndex = findMemory(ctx_, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        vkRequire(vkAllocateMemory(ctx_.device, &mai, nullptr, &texture_.memory), "vkAllocateMemory(texture)");
        vkRequire(vkBindImageMemory(ctx_.device, texture_.image, texture_.memory, 0), "vkBindImageMemory(texture)");
        VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vci.image = texture_.image;
        vci.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vci.format = VK_FORMAT_R8G8B8A8_UNORM;
        vci.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkRequire(vkCreateImageView(ctx_.device, &vci, nullptr, &texture_.view), "vkCreateImageView(texture)");
        // Command objects exist before the one-shot texture upload; every
        // submission fence-waits outside recording.
        {
            VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
            pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
            pci.queueFamilyIndex = ctx_.family;
            vkRequire(vkCreateCommandPool(ctx_.device, &pci, nullptr, &pool), "vkCreateCommandPool");
            VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
            cai.commandPool = pool;
            cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
            cai.commandBufferCount = 1;
            vkRequire(vkAllocateCommandBuffers(ctx_.device, &cai, &cmd_), "vkAllocateCommandBuffers");
            VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
            vkRequire(vkCreateFence(ctx_.device, &fci, nullptr, &fence_), "vkCreateFence");
        }
        textureStage_ = makeHostBuffer(ctx_, 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        const std::uint8_t texel[4] = {64, 128, 191, 255};
        std::memcpy(textureStage_.mapped, texel, sizeof(texel));
        vkRequire(vkResetCommandBuffer(cmd_, 0), "vkResetCommandBuffer(upload)");
        {
            VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            vkRequire(vkBeginCommandBuffer(cmd_, &bi), "vkBeginCommandBuffer(upload)");
            VkBufferImageCopy copy{};
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            copy.imageExtent = {1, 1, 1};
            VkImageMemoryBarrier2 toDst{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            toDst.srcStageMask = VK_PIPELINE_STAGE_2_NONE;
            toDst.srcAccessMask = VK_ACCESS_2_NONE;
            toDst.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            toDst.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            toDst.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            toDst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            toDst.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toDst.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toDst.image = texture_.image;
            toDst.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            dep.imageMemoryBarrierCount = 1;
            dep.pImageMemoryBarriers = &toDst;
            vkCmdPipelineBarrier2(cmd_, &dep);
            vkCmdCopyBufferToImage(cmd_, textureStage_.buffer, texture_.image,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            VkImageMemoryBarrier2 toShader{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            toShader.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            toShader.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            toShader.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
            toShader.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
            toShader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            toShader.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            toShader.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toShader.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toShader.image = texture_.image;
            toShader.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            dep.pImageMemoryBarriers = &toShader;
            vkCmdPipelineBarrier2(cmd_, &dep);
            vkRequire(vkEndCommandBuffer(cmd_), "vkEndCommandBuffer(upload)");
            VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
            si.commandBufferCount = 1;
            si.pCommandBuffers = &cmd_;
            vkRequire(vkQueueSubmit(ctx_.queue, 1, &si, fence_), "vkQueueSubmit(upload)");
            vkRequire(vkWaitForFences(ctx_.device, 1, &fence_, VK_TRUE, kFenceTimeoutNs), "vkWaitForFences(upload)");
            vkRequire(vkResetFences(ctx_.device, 1, &fence_), "vkResetFences(upload)");
        }
    }

    VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sci.magFilter = VK_FILTER_NEAREST;
    sci.minFilter = VK_FILTER_NEAREST;
    sci.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sci.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    vkRequire(vkCreateSampler(ctx_.device, &sci, nullptr, &sampler_), "vkCreateSampler");

    // One set serves both families: bindings 0-3 UBOs (b1 is skin-only), the
    // six statically used model textures t0..t5 at bindings 4..9, s0 at 16.
    const VkDescriptorSetLayoutBinding bindings[] = {
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {2, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {3, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1,
            VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT | VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT, nullptr},
        {4, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {5, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {6, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {7, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {8, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {9, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
        {16, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
    };
    VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    lci.bindingCount = static_cast<std::uint32_t>(std::size(bindings));
    lci.pBindings = bindings;
    vkRequire(vkCreateDescriptorSetLayout(ctx_.device, &lci, nullptr, &setLayout_), "vkCreateDescriptorSetLayout");

    VkDescriptorPoolSize sizes[3] = {
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 4},
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 6},
        {VK_DESCRIPTOR_TYPE_SAMPLER, 1},
    };
    VkDescriptorPoolCreateInfo pci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pci.maxSets = 1;
    pci.poolSizeCount = 3;
    pci.pPoolSizes = sizes;
    vkRequire(vkCreateDescriptorPool(ctx_.device, &pci, nullptr, &pool_), "vkCreateDescriptorPool");
    VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dai.descriptorPool = pool_;
    dai.descriptorSetCount = 1;
    dai.pSetLayouts = &setLayout_;
    vkRequire(vkAllocateDescriptorSets(ctx_.device, &dai, &set_), "vkAllocateDescriptorSets");

    const VkDescriptorBufferInfo bufInfos[4] = {
        {cb0_.buffer, 0, sizeof(level_rigid::DeferredConstants)},
        {cb1_.buffer, 0, sizeof(level_skin::Palettes)},
        {cb2_.buffer, 0, sizeof(LevelModelConstantsCpu)},
        {cb3_.buffer, 0, sizeof(LevelModelPnCpu)},
    };
    VkWriteDescriptorSet writes[11]{};
    for (std::uint32_t i = 0; i < 4; ++i)
    {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = set_;
        writes[i].dstBinding = i;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[i].pBufferInfo = &bufInfos[i];
    }
    VkDescriptorImageInfo texInfos[6]{};
    for (std::uint32_t i = 0; i < 6; ++i)
    {
        texInfos[i].imageView = texture_.view;
        texInfos[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        writes[4 + i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[4 + i].dstSet = set_;
        writes[4 + i].dstBinding = 4 + i;
        writes[4 + i].descriptorCount = 1;
        writes[4 + i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        writes[4 + i].pImageInfo = &texInfos[i];
    }
    VkDescriptorImageInfo samplerInfo{};
    samplerInfo.sampler = sampler_;
    writes[10].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    writes[10].dstSet = set_;
    writes[10].dstBinding = 16;
    writes[10].descriptorCount = 1;
    writes[10].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    writes[10].pImageInfo = &samplerInfo;
    vkUpdateDescriptorSets(ctx_.device, 11, writes, 0, nullptr);

    VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    plci.setLayoutCount = 1;
    plci.pSetLayouts = &setLayout_;
    vkRequire(vkCreatePipelineLayout(ctx_.device, &plci, nullptr, &pipelineLayout_), "vkCreatePipelineLayout");

    // Shader modules from the actual compiled game_deferred_spv.h arrays;
    // entry names are the reflected VSDeferred/HSModel/DSModel/PSDeferred.
    struct StageArray
    {
        const std::uint32_t* words;
        std::size_t count;
    };
    const StageArray sources[8] = {
        {gamevk::deferred_spv::rigidVSDeferred, sizeof(gamevk::deferred_spv::rigidVSDeferred) / sizeof(std::uint32_t)},
        {gamevk::deferred_spv::rigidHSModel, sizeof(gamevk::deferred_spv::rigidHSModel) / sizeof(std::uint32_t)},
        {gamevk::deferred_spv::rigidDSModel, sizeof(gamevk::deferred_spv::rigidDSModel) / sizeof(std::uint32_t)},
        {gamevk::deferred_spv::rigidPSDeferred, sizeof(gamevk::deferred_spv::rigidPSDeferred) / sizeof(std::uint32_t)},
        {gamevk::deferred_spv::skinVSDeferred, sizeof(gamevk::deferred_spv::skinVSDeferred) / sizeof(std::uint32_t)},
        {gamevk::deferred_spv::skinHSModel, sizeof(gamevk::deferred_spv::skinHSModel) / sizeof(std::uint32_t)},
        {gamevk::deferred_spv::skinDSModel, sizeof(gamevk::deferred_spv::skinDSModel) / sizeof(std::uint32_t)},
        {gamevk::deferred_spv::skinPSDeferred, sizeof(gamevk::deferred_spv::skinPSDeferred) / sizeof(std::uint32_t)},
    };
    for (std::size_t i = 0; i < modules_.size(); ++i)
    {
        VkShaderModuleCreateInfo mci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        mci.codeSize = sources[i].count * sizeof(std::uint32_t);
        mci.pCode = sources[i].words;
        vkRequire(vkCreateShaderModule(ctx_.device, &mci, nullptr, &modules_[i]), "vkCreateShaderModule");
    }

    // Vertex input ABI: slot 0 is family-specific, slot 1 (stride 32) carries
    // uv @0, tangent @8, binormal @20 for both rigid (locations 2..4) and
    // skin (locations 4..6).
    const VkVertexInputAttributeDescription rigidAttrs[5] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12},
        {2, 1, VK_FORMAT_R32G32_SFLOAT, 0},
        {3, 1, VK_FORMAT_R32G32B32_SFLOAT, 8},
        {4, 1, VK_FORMAT_R32G32B32_SFLOAT, 20},
    };
    const VkVertexInputAttributeDescription skinAttrs[7] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12},
        {2, 0, VK_FORMAT_R32G32B32A32_UINT, 24},
        {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 40},
        {4, 1, VK_FORMAT_R32G32_SFLOAT, 0},
        {5, 1, VK_FORMAT_R32G32B32_SFLOAT, 8},
        {6, 1, VK_FORMAT_R32G32B32_SFLOAT, 20},
    };
    rigidPipeline_ = makeTessPipeline(modules_[0], modules_[1], modules_[2], modules_[3],
        sizeof(CornerInput), rigidAttrs, 5);
    skinPipeline_ = makeTessPipeline(modules_[4], modules_[5], modules_[6], modules_[7],
        sizeof(SkinSlot0), skinAttrs, 7);
}

VkPipeline PnHarness::makeTessPipeline(VkShaderModule vs, VkShaderModule hs, VkShaderModule ds, VkShaderModule fs,
    std::uint32_t slot0Stride, const VkVertexInputAttributeDescription* attrs, std::uint32_t attrCount)
{
    const VkVertexInputBindingDescription vertexBindings[2] = {
        {0, slot0Stride, VK_VERTEX_INPUT_RATE_VERTEX},
        {1, sizeof(StreamInput), VK_VERTEX_INPUT_RATE_VERTEX},
    };
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vi.vertexBindingDescriptionCount = 2;
    vi.pVertexBindingDescriptions = vertexBindings;
    vi.vertexAttributeDescriptionCount = attrCount;
    vi.pVertexAttributeDescriptions = attrs;

    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_PATCH_LIST;

    VkPipelineTessellationStateCreateInfo tess{VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO};
    tess.patchControlPoints = 3;

    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = 1;
    vp.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;   // no cull, per the task
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo dsState{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    dsState.depthTestEnable = VK_TRUE;
    dsState.depthWriteEnable = VK_TRUE;
    dsState.depthCompareOp = VK_COMPARE_OP_LESS;

    VkPipelineColorBlendAttachmentState blend[3]{};
    for (std::uint32_t i = 0; i < 3; ++i)
        blend[i].colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                  VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    cb.attachmentCount = 3;
    cb.pAttachments = blend;

    const std::array<VkPipelineShaderStageCreateInfo, 4> stages = {
        VkPipelineShaderStageCreateInfo{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
            VK_SHADER_STAGE_VERTEX_BIT, vs, "VSDeferred", nullptr},
        VkPipelineShaderStageCreateInfo{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
            VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT, hs, "HSModel", nullptr},
        VkPipelineShaderStageCreateInfo{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
            VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT, ds, "DSModel", nullptr},
        VkPipelineShaderStageCreateInfo{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
            VK_SHADER_STAGE_FRAGMENT_BIT, fs, "PSDeferred", nullptr},
    };
    const VkDynamicState dynamics[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dyn.dynamicStateCount = 2;
    dyn.pDynamicStates = dynamics;

    const VkFormat colorFormats[3] = {
        VK_FORMAT_R32_UINT,
        VK_FORMAT_R8G8B8A8_UNORM,
        VK_FORMAT_R16G16B16A16_SFLOAT,
    };
    VkPipelineRenderingCreateInfo renderingInfo{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    renderingInfo.colorAttachmentCount = 3;
    renderingInfo.pColorAttachmentFormats = colorFormats;
    renderingInfo.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;

    VkGraphicsPipelineCreateInfo gpi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    gpi.pNext = &renderingInfo;
    gpi.stageCount = static_cast<std::uint32_t>(stages.size());
    gpi.pStages = stages.data();
    gpi.pVertexInputState = &vi;
    gpi.pInputAssemblyState = &ia;
    gpi.pTessellationState = &tess;
    gpi.pViewportState = &vp;
    gpi.pRasterizationState = &rs;
    gpi.pMultisampleState = &ms;
    gpi.pDepthStencilState = &dsState;
    gpi.pColorBlendState = &cb;
    gpi.pDynamicState = &dyn;
    gpi.layout = pipelineLayout_;
    VkPipeline pipeline = VK_NULL_HANDLE;
    vkRequire(vkCreateGraphicsPipelines(ctx_.device, VK_NULL_HANDLE, 1, &gpi, nullptr, &pipeline),
        "vkCreateGraphicsPipelines(tess)");
    return pipeline;
}

void PnHarness::recordAndSubmit(const std::function<void(VkCommandBuffer)>& record)
{
    vkRequire(vkResetCommandBuffer(cmd_, 0), "vkResetCommandBuffer");
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkRequire(vkBeginCommandBuffer(cmd_, &bi), "vkBeginCommandBuffer");
    record(cmd_);
    vkRequire(vkEndCommandBuffer(cmd_), "vkEndCommandBuffer");
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1;
    si.pCommandBuffers = &cmd_;
    vkRequire(vkQueueSubmit(ctx_.queue, 1, &si, fence_), "vkQueueSubmit");
    // Fence-waited readback happens strictly outside recording.
    vkRequire(vkWaitForFences(ctx_.device, 1, &fence_, VK_TRUE, kFenceTimeoutNs), "vkWaitForFences");
    vkRequire(vkResetFences(ctx_.device, 1, &fence_), "vkResetFences");
}

RunResult PnHarness::run(bool skin, float pnFactor, bool cullNormals)
{
    auto& pn = *static_cast<LevelModelPnCpu*>(cb3_.mapped);
    fillProjection(pn.pnProjection);
    pn.pnFactor = pnFactor;
    pn.pnPad[0] = 0.0f;
    pn.pnPad[1] = 0.0f;
    pn.pnPad[2] = 0.0f;

    // Flip the slot-0 normals to the camera-away configuration for the cull
    // run; the hull then keeps the four -1.0f cull factors and the patch
    // must produce no coverage at all.
    if (cullNormals)
    {
        if (skin)
        {
            auto* skin0 = static_cast<SkinSlot0*>(vertexSkinSlot0_.mapped);
            for (std::uint32_t i = 0; i < 3; ++i)
            {
                skin0[i].normal[0] = kCullCorners[i].normal[0];
                skin0[i].normal[1] = kCullCorners[i].normal[1];
                skin0[i].normal[2] = kCullCorners[i].normal[2];
            }
        }
        else
        {
            auto* rigid0 = static_cast<CornerInput*>(vertexRigidSlot0_.mapped);
            for (std::uint32_t i = 0; i < 3; ++i)
                rigid0[i] = kCullCorners[i];
        }
    }
    else
    {
        auto* rigid0 = static_cast<CornerInput*>(vertexRigidSlot0_.mapped);
        for (std::uint32_t i = 0; i < 3; ++i)
            rigid0[i] = kCorners[i];
        auto* skin0 = static_cast<SkinSlot0*>(vertexSkinSlot0_.mapped);
        for (std::uint32_t i = 0; i < 3; ++i)
        {
            skin0[i].normal[0] = kCorners[i].normal[0];
            skin0[i].normal[1] = kCorners[i].normal[1];
            skin0[i].normal[2] = kCorners[i].normal[2];
        }
    }

    recordAndSubmit([this, skin](VkCommandBuffer cmd) {
        const PlaneTarget* colors[3] = {&idTarget_, &albedoTarget_, &positionTarget_};
        VkImageMemoryBarrier2 toRender[4]{};
        for (std::uint32_t i = 0; i < 3; ++i)
        {
            toRender[i].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
            toRender[i].dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
            toRender[i].dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
            toRender[i].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            toRender[i].newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            toRender[i].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toRender[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toRender[i].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            toRender[i].image = colors[i]->image;
        }
        toRender[3].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
        toRender[3].dstStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
        toRender[3].dstAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        toRender[3].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        toRender[3].newLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        toRender[3].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toRender[3].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toRender[3].subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        toRender[3].image = depthTarget_.image;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dep.imageMemoryBarrierCount = 4;
        dep.pImageMemoryBarriers = toRender;
        vkCmdPipelineBarrier2(cmd, &dep);

        VkClearValue clears[4]{};
        clears[0].color.uint32[0] = 0u;  // ID
        clears[0].color.uint32[1] = 0u;
        clears[0].color.uint32[2] = 0u;
        clears[0].color.uint32[3] = 0u;
        clears[1].color.float32[0] = 16.0f / 255.0f;  // albedo
        clears[1].color.float32[1] = 32.0f / 255.0f;
        clears[1].color.float32[2] = 48.0f / 255.0f;
        clears[1].color.float32[3] = 1.0f;
        clears[2].color.float32[0] = 0.0f;  // position
        clears[2].color.float32[1] = 0.0f;
        clears[2].color.float32[2] = 0.0f;
        clears[2].color.float32[3] = 0.0f;
        clears[3].depthStencil.depth = 1.0f;  // depth
        clears[3].depthStencil.stencil = 0u;
        VkRenderingAttachmentInfo attachments[3]{};
        for (std::uint32_t i = 0; i < 3; ++i)
        {
            attachments[i].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            attachments[i].imageView = colors[i]->view;
            attachments[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            attachments[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            attachments[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            attachments[i].clearValue = clears[i];
        }
        VkRenderingAttachmentInfo depthAttachment{};
        depthAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        depthAttachment.imageView = depthTarget_.view;
        depthAttachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        depthAttachment.clearValue = clears[3];
        VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
        rendering.renderArea.extent = {kWidth, kHeight};
        rendering.layerCount = 1;
        rendering.colorAttachmentCount = 3;
        rendering.pColorAttachments = attachments;
        rendering.pDepthAttachment = &depthAttachment;
        vkCmdBeginRendering(cmd, &rendering);

        const VkViewport viewport{0.0f, static_cast<float>(kHeight), static_cast<float>(kWidth),
            -static_cast<float>(kHeight), 0.0f, 1.0f};  // full negative-height viewport
        const VkRect2D scissor{{0, 0}, {kWidth, kHeight}};
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, skin ? skinPipeline_ : rigidPipeline_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_, 0, 1, &set_, 0, nullptr);
        const VkBuffer slot0 = skin ? vertexSkinSlot0_.buffer : vertexRigidSlot0_.buffer;
        const VkDeviceSize offsets[2] = {0, 0};
        const VkBuffer vertexBuffers[2] = {slot0, vertexSlot1_.buffer};
        vkCmdBindVertexBuffers(cmd, 0, 2, vertexBuffers, offsets);
        vkCmdDraw(cmd, 3, 1, 0, 0);  // one patch of three control points
        vkCmdEndRendering(cmd);

        VkImageMemoryBarrier2 toTransfer[4]{};
        for (std::uint32_t i = 0; i < 3; ++i)
        {
            toTransfer[i].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
            toTransfer[i].srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
            toTransfer[i].srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
            toTransfer[i].dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            toTransfer[i].dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
            toTransfer[i].oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            toTransfer[i].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            toTransfer[i].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toTransfer[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            toTransfer[i].subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            toTransfer[i].image = colors[i]->image;
        }
        toTransfer[3].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
        toTransfer[3].srcStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
        toTransfer[3].srcAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        toTransfer[3].dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
        toTransfer[3].dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
        toTransfer[3].oldLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        toTransfer[3].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        toTransfer[3].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toTransfer[3].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toTransfer[3].subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        toTransfer[3].image = depthTarget_.image;
        dep.imageMemoryBarrierCount = 4;
        dep.pImageMemoryBarriers = toTransfer;
        vkCmdPipelineBarrier2(cmd, &dep);

        VkBufferImageCopy copies[4]{};
        copies[0].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copies[1].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copies[2].imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copies[3].imageSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
        for (std::uint32_t i = 0; i < 4; ++i)
            copies[i].imageExtent = {kWidth, kHeight, 1};
        vkCmdCopyImageToBuffer(cmd, idTarget_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, stageId_.buffer, 1, &copies[0]);
        vkCmdCopyImageToBuffer(cmd, albedoTarget_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, stageAlbedo_.buffer, 1, &copies[1]);
        vkCmdCopyImageToBuffer(cmd, positionTarget_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, stagePosition_.buffer, 1, &copies[2]);
        vkCmdCopyImageToBuffer(cmd, depthTarget_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, stageDepth_.buffer, 1, &copies[3]);
    });

    const VkDeviceSize pixelBytes = static_cast<VkDeviceSize>(kWidth) * kHeight;
    RunResult out;
    out.id.resize(static_cast<std::size_t>(pixelBytes * 4));
    out.albedo.resize(static_cast<std::size_t>(pixelBytes * 4));
    out.position.resize(static_cast<std::size_t>(pixelBytes * 8));
    out.depth.resize(static_cast<std::size_t>(pixelBytes * 4));
    std::memcpy(out.id.data(), stageId_.mapped, out.id.size());
    std::memcpy(out.albedo.data(), stageAlbedo_.mapped, out.albedo.size());
    std::memcpy(out.position.data(), stagePosition_.mapped, out.position.size());
    std::memcpy(out.depth.data(), stageDepth_.mapped, out.depth.size());
    out.digests[0] = digest(out.id);
    out.digests[1] = digest(out.albedo);
    out.digests[2] = digest(out.position);
    out.digests[3] = digest(out.depth);
    out.covered = 0;
    for (std::uint32_t p = 0; p < static_cast<std::uint32_t>(pixelBytes); ++p)
    {
        std::uint32_t id = 0;
        std::memcpy(&id, out.id.data() + static_cast<std::size_t>(p) * 4, sizeof(id));
        if (id == kDrawId)
            ++out.covered;
    }
    return out;
}

void PnHarness::destroy()
{
    if (!ctx_.device)
        return;
    vkDeviceWaitIdle(ctx_.device);
    const auto destroyBuffer = [this](HostBuffer& buffer) {
        if (buffer.buffer) vkDestroyBuffer(ctx_.device, buffer.buffer, nullptr);
        if (buffer.memory) vkFreeMemory(ctx_.device, buffer.memory, nullptr);
        buffer = HostBuffer{};
    };
    const auto destroyPlane = [this](PlaneTarget& plane) {
        if (plane.view) vkDestroyImageView(ctx_.device, plane.view, nullptr);
        if (plane.image) vkDestroyImage(ctx_.device, plane.image, nullptr);
        if (plane.memory) vkFreeMemory(ctx_.device, plane.memory, nullptr);
        plane = PlaneTarget{};
    };
    if (rigidPipeline_) vkDestroyPipeline(ctx_.device, rigidPipeline_, nullptr);
    rigidPipeline_ = VK_NULL_HANDLE;
    if (skinPipeline_) vkDestroyPipeline(ctx_.device, skinPipeline_, nullptr);
    skinPipeline_ = VK_NULL_HANDLE;
    for (VkShaderModule& shaderModule : modules_)
    {
        if (shaderModule) vkDestroyShaderModule(ctx_.device, shaderModule, nullptr);
        shaderModule = VK_NULL_HANDLE;
    }
    if (pipelineLayout_) vkDestroyPipelineLayout(ctx_.device, pipelineLayout_, nullptr);
    pipelineLayout_ = VK_NULL_HANDLE;
    if (pool_) vkDestroyDescriptorPool(ctx_.device, pool_, nullptr);
    pool_ = VK_NULL_HANDLE;
    if (setLayout_) vkDestroyDescriptorSetLayout(ctx_.device, setLayout_, nullptr);
    setLayout_ = VK_NULL_HANDLE;
    set_ = VK_NULL_HANDLE;
    if (sampler_) vkDestroySampler(ctx_.device, sampler_, nullptr);
    sampler_ = VK_NULL_HANDLE;
    if (fence_) vkDestroyFence(ctx_.device, fence_, nullptr);
    fence_ = VK_NULL_HANDLE;
    if (cmd_) vkFreeCommandBuffers(ctx_.device, pool, 1, &cmd_);
    cmd_ = VK_NULL_HANDLE;
    if (pool) vkDestroyCommandPool(ctx_.device, pool, nullptr);
    pool = VK_NULL_HANDLE;
    destroyBuffer(textureStage_);
    destroyBuffer(stageId_);
    destroyBuffer(stageAlbedo_);
    destroyBuffer(stagePosition_);
    destroyBuffer(stageDepth_);
    destroyBuffer(cb0_);
    destroyBuffer(cb1_);
    destroyBuffer(cb2_);
    destroyBuffer(cb3_);
    destroyBuffer(vertexRigidSlot0_);
    destroyBuffer(vertexSkinSlot0_);
    destroyBuffer(vertexSlot1_);
    destroyPlane(texture_);
    destroyPlane(idTarget_);
    destroyPlane(albedoTarget_);
    destroyPlane(positionTarget_);
    destroyPlane(depthTarget_);
}

}  // namespace

const std::vector<std::uint8_t>& planeOf(const RunResult& run, int index)
{
    switch (index)
    {
    case 0: return run.id;
    case 1: return run.albedo;
    case 2: return run.position;
    default: return run.depth;
    }
}

// Independent per-pixel validation of one visible run: coverage exists, the
// ID plane carries exactly the draw id on covered pixels and stays zero
// elsewhere, albedo is the exact t0 texel plus the Flat gloss byte 2, the
// position plane carries a finite octahedral normal, the Flat material code
// 11, a plausible hemi code and a view depth near kViewZ, the depth plane
// stays inside (0,1), uncovered pixels hold the exact clear payload, and the
// decoded normals are not flat across the patch.
bool verifyRun(const char* name, const RunResult& run, std::string& err)
{
    if (run.covered == 0)
    {
        err = std::string(name) + ": no submitted coverage";
        return false;
    }
    static constexpr std::uint8_t kCoveredAlbedo[4] = {64, 128, 191, 2};
    static constexpr std::uint8_t kClearAlbedo[4] = {16, 32, 48, 255};
    const std::size_t pixels = static_cast<std::size_t>(kWidth) * kHeight;
    std::uint32_t covered = 0;
    float firstNormal[3] = {0.0f, 0.0f, 0.0f};
    float lastNormal[3] = {0.0f, 0.0f, 0.0f};
    bool haveFirst = false;
    for (std::size_t p = 0; p < pixels; ++p)
    {
        const std::uint8_t* idPx = run.id.data() + p * 4;
        const std::uint8_t* albedoPx = run.albedo.data() + p * 4;
        const std::uint8_t* positionPx = run.position.data() + p * 8;
        const std::uint8_t* depthPx = run.depth.data() + p * 4;
        std::uint32_t id = 0;
        std::memcpy(&id, idPx, sizeof(id));
        if (id == kDrawId)
        {
            ++covered;
            if (std::memcmp(albedoPx, kCoveredAlbedo, 4) != 0)
            {
                err = std::string(name) + ": covered albedo bytes wrong at pixel " + std::to_string(p);
                return false;
            }
            float normal[3] = {0.0f, 0.0f, 0.0f};
            decodeNormal(positionPx, normal);
            const std::uint16_t zHalf = static_cast<std::uint16_t>(static_cast<unsigned>(positionPx[4]) |
                (static_cast<unsigned>(positionPx[5]) << 8));
            const float viewDepth = floatFromHalf(zHalf);
            if (!(viewDepth > 4.5f && viewDepth < 7.5f))
            {
                err = std::string(name) + ": covered view depth " + std::to_string(viewDepth) +
                      " out of range at pixel " + std::to_string(p);
                return false;
            }
            const std::uint16_t wordHalf = static_cast<std::uint16_t>(static_cast<unsigned>(positionPx[6]) |
                (static_cast<unsigned>(positionPx[7]) << 8));
            std::uint32_t word = 0;
            const float widened = floatFromHalf(wordHalf);
            std::memcpy(&word, &widened, sizeof(word));
            const std::uint32_t materialCode = ((word >> 21) & 15u) + ((word >> 27) & 16u);
            const std::uint32_t hemiCode = (word >> 13) & 255u;
            const float hemi = static_cast<float>(hemiCode) / 254.8f;
            if (materialCode != 11u)
            {
                err = std::string(name) + ": material code " + std::to_string(materialCode) +
                      " wrong at pixel " + std::to_string(p);
                return false;
            }
            if (!(hemi > 0.12f && hemi < 0.5f))
            {
                err = std::string(name) + ": hemi " + std::to_string(hemi) +
                      " out of range at pixel " + std::to_string(p);
                return false;
            }
            float depth = 0.0f;
            std::memcpy(&depth, depthPx, sizeof(depth));
            if (!(depth > 0.0f && depth < 1.0f))
            {
                err = std::string(name) + ": covered depth " + std::to_string(depth) +
                      " out of (0,1) at pixel " + std::to_string(p);
                return false;
            }
            if (!haveFirst)
            {
                firstNormal[0] = normal[0]; firstNormal[1] = normal[1]; firstNormal[2] = normal[2];
                haveFirst = true;
            }
            lastNormal[0] = normal[0]; lastNormal[1] = normal[1]; lastNormal[2] = normal[2];
        }
        else
        {
            if (id != 0u)
            {
                err = std::string(name) + ": unexpected id " + std::to_string(id) +
                      " at pixel " + std::to_string(p);
                return false;
            }
            if (std::memcmp(albedoPx, kClearAlbedo, 4) != 0)
            {
                err = std::string(name) + ": uncovered albedo bytes wrong at pixel " + std::to_string(p);
                return false;
            }
            for (std::size_t b = 0; b < 8; ++b)
            {
                if (positionPx[b] != 0)
                {
                    err = std::string(name) + ": uncovered position plane not zero at pixel " + std::to_string(p);
                    return false;
                }
            }
            float depth = 0.0f;
            std::memcpy(&depth, depthPx, sizeof(depth));
            if (depth != 1.0f)
            {
                err = std::string(name) + ": uncovered depth " + std::to_string(depth) +
                      " not the clear value at pixel " + std::to_string(p);
                return false;
            }
        }
    }
    if (covered != run.covered)
    {
        err = std::string(name) + ": covered count mismatch";
        return false;
    }
    const float dot = firstNormal[0] * lastNormal[0] + firstNormal[1] * lastNormal[1] +
        firstNormal[2] * lastNormal[2];
    if (!(dot < 0.999f))
    {
        err = std::string(name) + ": decoded normals are flat across the patch";
        return false;
    }
    return true;
}

// Optional raw-plane dump for offline comparison (used only with --dump).
void dumpRun(const std::filesystem::path& dir, const std::string& stem, const RunResult& run)
{
    if (dir.empty())
        return;
    static const char* kSuffixes[4] = {".id.raw", ".albedo.raw", ".position.raw", ".depth.raw"};
    for (int i = 0; i < 4; ++i)
    {
        FILE* file = nullptr;
        const std::filesystem::path path = dir / (stem + kSuffixes[i]);
        if (_wfopen_s(&file, path.c_str(), L"wbx") != 0 || file == nullptr)
            throw std::runtime_error("cannot create dump file " + path.string());
        const std::vector<std::uint8_t>& plane = planeOf(run, i);
        const std::size_t written = std::fwrite(plane.data(), 1, plane.size(), file);
        std::fclose(file);
        if (written != plane.size())
            throw std::runtime_error("incomplete dump file " + path.string());
    }
}
// CPU expectation for the cleared planes (the hull-culled run must match this
// byte for byte: no coverage at all).
RunResult clearedExpectation()
{
    RunResult out;
    const std::size_t idBytes = static_cast<std::size_t>(kWidth) * kHeight * 4;
    const std::size_t positionBytes = static_cast<std::size_t>(kWidth) * kHeight * 8;
    out.id.assign(idBytes, 0);
    out.position.assign(positionBytes, 0);
    out.albedo.resize(idBytes);
    for (std::size_t i = 0; i < idBytes; i += 4)
    {
        out.albedo[i] = 16;
        out.albedo[i + 1] = 32;
        out.albedo[i + 2] = 48;
        out.albedo[i + 3] = 255;
    }
    out.depth.resize(idBytes);
    const float one = 1.0f;
    for (std::size_t i = 0; i < idBytes; i += 4)
        std::memcpy(&out.depth[i], &one, sizeof(one));
    out.digests[0] = digest(out.id);
    out.digests[1] = digest(out.albedo);
    out.digests[2] = digest(out.position);
    out.digests[3] = digest(out.depth);
    return out;
}

bool bytesEqual(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b)
{
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size()) == 0;
}

bool planesEqual(const RunResult& a, const RunResult& b, const std::string& name, std::string& err)
{
    static const char* kNames[4] = {"id", "albedo", "position", "depth"};
    for (int i = 0; i < 4; ++i)
    {
        if (!bytesEqual(planeOf(a, i), planeOf(b, i)))
        {
            err = name + ": plane " + kNames[i] + " differs (digests " +
                  std::to_string(a.digests[i]) + " vs " + std::to_string(b.digests[i]) + ")";
            return false;
        }
    }
    return true;
}

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    std::cout << std::unitbuf;
    std::cerr << std::unitbuf;

    std::filesystem::path dumpRoot;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--dump")
        {
            if (i + 1 >= argc)
            {
                std::cerr << "Error: --dump requires an existing empty directory\n";
                return 2;
            }
            dumpRoot = argv[++i];
        }
        else
        {
            std::cerr << "Unknown argument: " << arg << "\n";
            return 2;
        }
    }
    if (!dumpRoot.empty())
    {
        std::error_code ec;
        if (!std::filesystem::is_directory(dumpRoot, ec) || !std::filesystem::is_empty(dumpRoot, ec))
        {
            std::cerr << "Error: --dump requires an existing empty directory\n";
            return 2;
        }
    }

    // Gate check 1 (negative control for the opt-in): without
    // Options::tessellationShader the confirmed flag must stay false and no
    // unrelated flag may move.
    {
        vkwsi::Context noTess;
        vkwsi::Context::Options opts;
        opts.validation = true;
        opts.log = [](const std::string& msg) { std::cout << "[vkwsi] " << msg << "\n"; };
        if (!noTess.create(opts))
        {
            std::cerr << "vkwsi::Context::create failed (no opt-in): " << noTess.error()
                      << (noTess.environmentUnavailable() ? " [environment unavailable]" : "") << "\n";
            noTess.destroy();
            return noTess.environmentUnavailable() ? 3 : 1;
        }
        if (!noTess.validationActive)
        {
            std::cerr << "FAIL: validation layer is not active (no opt-in)\n";
            noTess.destroy();
            return 1;
        }
        if (noTess.tessellationShader)
        {
            std::cerr << "FAIL: tessellationShader confirmed without the opt-in\n";
            noTess.destroy();
            return 1;
        }
        if (noTess.bresenhamLines)
        {
            std::cerr << "FAIL: unrelated bresenhamLines flag moved without its opt-in\n";
            noTess.destroy();
            return 1;
        }
        if (noTess.maintenance4)
        {
            std::cerr << "FAIL: unrelated maintenance4 flag moved without the tessellation opt-in\n";
            noTess.destroy();
            return 1;
        }
        noTess.destroy();
        if (noTess.validationErrors.load() != 0u || noTess.validationWarnings.load() != 0u)
        {
            std::cerr << "FAIL: no-opt-in context reported validation errors=" << noTess.validationErrors.load()
                      << ", warnings=" << noTess.validationWarnings.load() << "\n";
            return 1;
        }
    }

    // Gate check 2: the opt-in must reject unsuitable adapters during
    // selection and confirm the feature on the selected one.
    vkwsi::Context ctx;
    {
        vkwsi::Context::Options opts;
        opts.validation = true;  // layer + synchronization validation
        opts.tessellationShader = true;
        opts.log = [](const std::string& msg) { std::cout << "[vkwsi] " << msg << "\n"; };
        if (!ctx.create(opts))
        {
            std::cerr << "vkwsi::Context::create failed (opt-in): " << ctx.error()
                      << (ctx.environmentUnavailable() ? " [environment unavailable]" : "") << "\n";
            ctx.destroy();
            return ctx.environmentUnavailable() ? 3 : 1;
        }
    }
    if (!ctx.validationActive)
    {
        std::cerr << "FAIL: validation layer is not active\n";
        ctx.destroy();
        return 1;
    }
    if (!ctx.tessellationShader)
    {
        std::cerr << "FAIL: tessellationShader opt-in was not confirmed\n";
        ctx.destroy();
        return 1;
    }
    {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(ctx.physical, &props);
        if (props.limits.maxTessellationPatchSize < 3 || props.limits.maxTessellationGenerationLevel < 8)
        {
            std::cerr << "FAIL: confirmed adapter lacks the PN patch/control limits\n";
            ctx.destroy();
            return 1;
        }
    }
    {
        // N7.1 Patch 3: with the tessellation opt-in the confirmed
        // maintenance4 state must match the selected physical device's
        // Vulkan 1.3 support (enabled when available, off when not).
        VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
        VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
        f2.pNext = &f13;
        vkGetPhysicalDeviceFeatures2(ctx.physical, &f2);
        const bool physicalMaintenance4 = f13.maintenance4 == VK_TRUE;
        if (ctx.maintenance4 != physicalMaintenance4)
        {
            std::cerr << "FAIL: maintenance4 confirmed " << ctx.maintenance4 << " but the selected physical device reports "
                      << physicalMaintenance4 << "\n";
            ctx.destroy();
            return 1;
        }
    }

    int exitCode = 0;
    std::string failureMsg;
    std::uint32_t submittedRuns = 0;
    unsigned injectedErrors = 0;
    try
    {
        PnHarness harness(ctx);
        const RunResult cleared = clearedExpectation();
        // Production factors are the validated 1..7 inputs (mapping
        // 1, 2, 4, 4, 8, 8, 8); 8 exists here only as the internal expected
        // value for the 5/6/7 equality checks, never as a production input.
        const float factors[7] = {1.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f, 8.0f};
        const char* factorNames[7] = {"1", "3", "4", "5", "6", "7", "8"};
        const bool families[2] = {false, true};
        for (const bool skin : families)
        {
            const char* familyName = skin ? "skin" : "rigid";
            RunResult runs[7];
            for (int i = 0; i < 7; ++i)
            {
                runs[i] = harness.run(skin, factors[i], false);
                ++submittedRuns;
                const std::string runName = std::string(familyName) + " factor " + factorNames[i];
                if (!verifyRun(runName.c_str(), runs[i], failureMsg))
                    throw std::runtime_error(runName + " verification failed: " + failureMsg);
                dumpRun(dumpRoot, std::string(familyName) + "_f" + factorNames[i], runs[i]);
            }
            if (!planesEqual(runs[1], runs[2], std::string(familyName) + " factor 3 vs 4 (clamped rounding)", failureMsg))
                throw std::runtime_error(failureMsg);
            for (int i = 4; i < 7; ++i)
            {
                if (!planesEqual(runs[3], runs[i],
                    std::string(familyName) + " factor 5/6/7 vs 8 (clamped rounding)", failureMsg))
                    throw std::runtime_error(failureMsg);
            }
            // Negative controls: the equality checks must be able to fail.
            if (planesEqual(runs[2], runs[6], "", failureMsg))
                throw std::runtime_error(std::string(familyName) +
                    " negative control failed: factor 4 planes equal factor 8 planes");
            if (planesEqual(runs[0], runs[6], "", failureMsg))
                throw std::runtime_error(std::string(familyName) +
                    " negative control failed: factor 1 planes equal factor 8 planes");
            RunResult tampered = runs[2];
            for (std::size_t p = 0; p < static_cast<std::size_t>(kWidth) * kHeight; ++p)
            {
                std::uint32_t id = 0;
                std::memcpy(&id, tampered.id.data() + p * 4, sizeof(id));
                if (id == kDrawId)
                {
                    const std::uint32_t wrong = kDrawId + 1u;
                    std::memcpy(tampered.id.data() + p * 4, &wrong, sizeof(wrong));
                    break;
                }
            }
            if (planesEqual(tampered, runs[2], "", failureMsg))
                throw std::runtime_error(std::string(familyName) +
                    " negative control failed: a tampered id pixel was not detected");
            // Hull back-face cull on the suitable camera-away case: the four
            // -1.0f cull factors must leave exactly the cleared planes.
            const RunResult culled = harness.run(skin, 4.0f, true);
            ++submittedRuns;
            if (!planesEqual(culled, cleared, std::string(familyName) + " hull cull", failureMsg))
                throw std::runtime_error(std::string(familyName) +
                    ": shader-side negative cull did not leave the clear planes: " + failureMsg);
            dumpRun(dumpRoot, std::string(familyName) + "_cull", culled);
            std::cout << familyName << ": factors 1,3,4,5,6,7,8 verified, equality 3=4 and 5=6=7=8 confirmed, "
                         "hull cull clean (covered pixels at factor 8: " << runs[6].covered << ")\n";
        }
        // Validation-counter negative control: zero pre-injection errors/warnings,
        // then the synthetic message must move the error counter by exactly one.
        const unsigned errorsBefore = ctx.validationErrors.load();
        const unsigned warningsBefore = ctx.validationWarnings.load();
        if (errorsBefore != 0u || warningsBefore != 0u)
        {
            throw std::runtime_error("pre-injection validation errors=" + std::to_string(errorsBefore) +
                ", warnings=" + std::to_string(warningsBefore) + " (expected 0/0)");
        }
        ctx.injectValidationMessage();
        injectedErrors = 1u;
        if (ctx.validationErrors.load() != 1u)
            throw std::runtime_error("injected validation message did not move the error counter to 1");
        std::cout << "injected validation message moved the error counter (negative control)\n";
    }
    catch (const std::exception& ex)
    {
        failureMsg = std::string("Exception: ") + ex.what();
        exitCode = 1;
    }

    ctx.destroy();

    const unsigned valErrors = ctx.validationErrors.load();
    const unsigned valWarnings = ctx.validationWarnings.load();
    std::cout << "Runs submitted: " << submittedRuns
              << ", validationErrors=" << valErrors
              << ", validationWarnings=" << valWarnings << "\n";
    if (valErrors != injectedErrors || valWarnings != 0u)
    {
        std::cerr << "Vulkan validation/synchronization reported errors=" << valErrors
                  << " (expected " << injectedErrors << " injected only), warnings=" << valWarnings << "\n";
        exitCode = 1;
    }
    if (exitCode != 0)
    {
        if (!failureMsg.empty())
            std::cerr << "FAIL: " << failureMsg << "\n";
        return exitCode;
    }
    std::cout << "PASS: deferred PN tessellation checks succeeded (rigid and skin VSDeferred+HSModel+DSModel+"
                 "PSDeferred, factor 1 and curved subdivisions, 3=4 and 5=6=7=8 clamp equality, "
                 "shader-side negative cull, negative controls, validation counters)\n";
    return 0;
}
