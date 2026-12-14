// N7 M1 A deferred-lighting targets offscreen harness by GLM 5.3 Flash (Z.AI, T3 Code), December 2026.
// CPU-built only; the binary exercises a real Vulkan device but must never be
// launched from automation: run it manually under the shared test lock.
// N71Targets2 revision by GLM 5.3 Flash (Z.AI, T3 Code), 14 December 2026:
// corrected half literals (-0.75f = 0xBA00, 12.5f = 0x4A40) with subnormal /
// underflow coverage and a guarded self-check, a submitted probe epoch (its
// recording is ended, submitted and fence-waited before any drain/reset, all
// probe plumbing RAII), explicit colour->colour WAW ordering between
// duplicate unsampled clears, submitted toSampled/toAttachment transitions
// and new state-machine regressions.
// N71Targets3 revision by Claude Sonnet 5.5 (claude-sonnet-5-5, Anthropic,
// Claude Code in T3 Code), 14 December 2026: null device/physical handle
// rejection, null command buffer and invalid plane probes, and negative
// beginFrame-required probes on reused (same-size) slots, both from the
// attachment layout (probe instance) and with a plane left sampled (slot 1
// after E4); plus a positive re-armed reuse epoch on the probe.
// N71Targets4 revision by GLM 5.3 Flash (Z.ai, T3 Code), 14 December 2026:
// only sampled epochs mark the harness slot pending (an unsampled epoch
// stages no capture), drainSlot still fence-waits every slot before that
// check, the unsampled E4 is retired by an explicit drainAll with a
// no-pending assertion before slot 1 is rebound, and the submitted-epoch
// count is reported accurately on early failure paths.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

// LIGHT_TARGETS_TEST_CPU_ONLY compiles the pure-CPU part only (the binary16
// encoder and its self-check): a scratch runner includes this file with the
// macro set and sees no Vulkan headers, no GPU harness and no main().
#ifndef LIGHT_TARGETS_TEST_CPU_ONLY
#include "light_targets.h"
#include "vkwsi_context.h"

#include <vulkan/vk_enum_string_helper.h>
#endif

#include <array>
#include <cstdarg>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace
{
// IEEE 754 binary16 round-to-nearest-even, CPU side only. Every payload value
// is exactly representable, and the self-check below pins the encoder against
// known bit patterns - including subnormals and underflow to zero - before any
// GPU bytes are compared.
uint16_t halfFromFloat(float value)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    const uint16_t sign = static_cast<uint16_t>((bits >> 16) & 0x8000u);
    const uint32_t rest = bits & 0x7FFFFFFFu;
    if (rest >= 0x7F800000u)
        return static_cast<uint16_t>(sign | (rest > 0x7F800000u ? 0x7E00u : 0x7C00u));
    if (rest == 0)
        return sign;
    const int32_t exponent = static_cast<int32_t>((rest >> 23) & 0xFFu) - 127;
    const uint32_t mantissa = rest & 0x007FFFFFu;
    if (exponent > 15)
        return static_cast<uint16_t>(sign | 0x7C00u);
    if (exponent >= -14)
    {
        const uint32_t half = (static_cast<uint32_t>(exponent + 15) << 10) | (mantissa >> 13);
        const uint32_t roundBits = mantissa & 0x1FFFu;
        const uint32_t rounded =
            half + ((roundBits > 0x1000u) || (roundBits == 0x1000u && (half & 1u)) ? 1u : 0u);
        return static_cast<uint16_t>(sign | rounded);
    }
    // Subnormal half: the implicit leading one slides below 2^-14.
    const uint32_t full = mantissa | 0x00800000u;
    const int32_t shift = 13 - exponent - 14;
    const uint32_t half = full >> shift;
    const uint32_t roundBits = full & ((1u << shift) - 1u);
    const uint32_t halfPoint = 1u << (shift - 1);
    const uint32_t increment =
        (roundBits > halfPoint || (roundBits == halfPoint && (half & 1u))) ? 1u : 0u;
    return static_cast<uint16_t>(sign | (half + increment));
}

unsigned g_halfChecks = 0;

void checkHalf(uint16_t actual, uint16_t expected, float value)
{
    ++g_halfChecks;
    if (actual != expected)
        throw std::runtime_error("half encoder self-check failed for value " + std::to_string(value));
}

void selfCheckHalfEncoder()
{
    checkHalf(halfFromFloat(0.0f), 0x0000u, 0.0f);
    checkHalf(halfFromFloat(0.125f), 0x3000u, 0.125f);
    checkHalf(halfFromFloat(0.25f), 0x3400u, 0.25f);
    checkHalf(halfFromFloat(0.5f), 0x3800u, 0.5f);
    checkHalf(halfFromFloat(1.0f), 0x3C00u, 1.0f);
    checkHalf(halfFromFloat(1.5f), 0x3E00u, 1.5f);
    checkHalf(halfFromFloat(2.0f), 0x4000u, 2.0f);
    checkHalf(halfFromFloat(2.5f), 0x4100u, 2.5f);
    checkHalf(halfFromFloat(3.0f), 0x4200u, 3.0f);
    checkHalf(halfFromFloat(4.0f), 0x4400u, 4.0f);
    checkHalf(halfFromFloat(5.0f), 0x4500u, 5.0f);
    checkHalf(halfFromFloat(6.0f), 0x4600u, 6.0f);
    checkHalf(halfFromFloat(8.0f), 0x4800u, 8.0f);
    checkHalf(halfFromFloat(12.5f), 0x4A40u, 12.5f);
    checkHalf(halfFromFloat(16.0f), 0x4C00u, 16.0f);
    checkHalf(halfFromFloat(32.0f), 0x5000u, 32.0f);
    checkHalf(halfFromFloat(1000.0f), 0x63D0u, 1000.0f);
    checkHalf(halfFromFloat(65504.0f), 0x7BFFu, 65504.0f);
    checkHalf(halfFromFloat(65520.0f), 0x7C00u, 65520.0f);
    checkHalf(halfFromFloat(-0.0f), 0x8000u, -0.0f);
    // -0.75f is 0xBA00 (0xBE00 would be -1.5); 12.5f is 0x4A40 (0x4A00 is 12.0).
    checkHalf(halfFromFloat(-0.75f), 0xBA00u, -0.75f);
    checkHalf(halfFromFloat(-2.0f), 0xC000u, -2.0f);
    // Normal floor, subnormals and underflow (round-to-nearest-even).
    checkHalf(halfFromFloat(0x1p-14f), 0x0400u, 0x1p-14f);
    checkHalf(halfFromFloat(0x1p-15f), 0x0200u, 0x1p-15f);
    checkHalf(halfFromFloat(0x1p-24f), 0x0001u, 0x1p-24f);
    checkHalf(halfFromFloat(0x1p-25f), 0x0000u, 0x1p-25f);
    checkHalf(halfFromFloat(1e-45f), 0x0000u, 1e-45f);
    // Non-finite inputs.
    checkHalf(halfFromFloat(INFINITY), 0x7C00u, INFINITY);
    checkHalf(halfFromFloat(-INFINITY), 0xFC00u, -INFINITY);
    checkHalf(halfFromFloat(std::numeric_limits<float>::quiet_NaN()), 0x7E00u,
        std::numeric_limits<float>::quiet_NaN());
    std::cout << "[light] half encoder self-check passed (" << g_halfChecks << " literals)\n";
}

} // namespace

// Everything below drives a real Vulkan device. LIGHT_TARGETS_TEST_CPU_ONLY
// compiles it out so a scratch runner can run the half-encoder self-check
// with no Vulkan headers, no GPU harness and no main().
#ifndef LIGHT_TARGETS_TEST_CPU_ONLY

namespace
{

constexpr uint32_t kWidth = 97;
constexpr uint32_t kHeight = 19;
constexpr uint32_t kSmallWidth = 33;
constexpr uint32_t kSmallHeight = 17;
constexpr uint32_t kSlotCount = 2;
constexpr uint64_t kFenceTimeoutNs = 10'000'000'000ULL;
constexpr uint32_t kRawPosition = static_cast<uint32_t>(gamevk::LightTargets::Raw::Position);
constexpr uint32_t kRawAlbedo = static_cast<uint32_t>(gamevk::LightTargets::Raw::Albedo);
constexpr uint32_t kRawAccum = static_cast<uint32_t>(gamevk::LightTargets::Raw::Accum);
constexpr uint32_t kRawScene = static_cast<uint32_t>(gamevk::LightTargets::Raw::Scene);
constexpr uint32_t kRawSky = static_cast<uint32_t>(gamevk::LightTargets::Raw::Sky);
constexpr uint32_t kRawWeather = static_cast<uint32_t>(gamevk::LightTargets::Raw::Weather);

void __cdecl logCallback(const char* fmt, ...)
{
    if (!fmt)
        return;
    std::array<char, 1024> buf{};
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf.data(), buf.size(), fmt, args);
    va_end(args);
    std::cout << "[light] " << buf.data() << "\n";
}

void vkRequire(VkResult res, const char* op)
{
    if (res != VK_SUCCESS)
        throw std::runtime_error(std::string(op) + ": " + string_VkResult(res));
}

std::vector<uint8_t> expectedRgba8(uint32_t width, uint32_t height, const std::array<uint8_t, 4>& px)
{
    std::vector<uint8_t> out(static_cast<size_t>(width) * height * 4u);
    for (size_t i = 0; i < static_cast<size_t>(width) * height; ++i)
        for (uint32_t c = 0; c < 4; ++c)
            out[i * 4u + c] = px[c];
    return out;
}

std::vector<uint8_t> expectedFp16(uint32_t width, uint32_t height, const std::array<float, 4>& px)
{
    std::array<uint16_t, 4> half{};
    for (uint32_t c = 0; c < 4; ++c)
        half[c] = halfFromFloat(px[c]);
    std::vector<uint8_t> out(static_cast<size_t>(width) * height * 8u);
    for (size_t i = 0; i < static_cast<size_t>(width) * height; ++i)
        for (uint32_t c = 0; c < 4; ++c)
        {
            // Tight little-endian u16 words, component 0 first.
            out[i * 8u + c * 2u] = static_cast<uint8_t>(half[c] & 0xFFu);
            out[i * 8u + c * 2u + 1] = static_cast<uint8_t>((half[c] >> 8) & 0xFFu);
        }
    return out;
}

bool expectRaw(const std::string& label, const std::vector<uint8_t>& actual,
    const std::vector<uint8_t>& expected, std::string& err)
{
    if (actual.size() != expected.size())
    {
        err = label + " size mismatch: got " + std::to_string(actual.size()) + ", expected " +
              std::to_string(expected.size());
        return false;
    }
    for (size_t i = 0; i < expected.size(); ++i)
    {
        if (actual[i] != expected[i])
        {
            err = label + " byte mismatch at offset " + std::to_string(i) + ": got " +
                  std::to_string(actual[i]) + ", expected " + std::to_string(expected[i]);
            return false;
        }
    }
    return true;
}

template <typename Fn>
bool expectThrows(Fn&& fn, const char* message, std::string& failureMsg)
{
    try
    {
        fn();
    }
    catch (const std::runtime_error& ex)
    {
        if (std::strcmp(ex.what(), message) != 0)
        {
            failureMsg = std::string("guard threw unexpected message: expected \"") + message +
                         "\", got \"" + ex.what() + "\"";
            return false;
        }
        return true;
    }
    failureMsg = std::string("guard did not throw: ") + message;
    return false;
}

// Throwing wrapper around expectThrows for the probe sequences.
template <typename Fn>
void mustThrow(Fn&& fn, const char* message)
{
    std::string failure;
    if (!expectThrows(std::forward<Fn>(fn), message, failure))
        throw std::runtime_error(failure);
}

bool checkCond(bool ok, const std::string& message, std::string& failureMsg)
{
    if (!ok && failureMsg.empty())
        failureMsg = message;
    return ok;
}

void writeNew(const std::filesystem::path& path, const void* data, size_t bytes)
{
    FILE* file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"wbx") != 0 || file == nullptr)
        throw std::runtime_error("cannot create new raw dump file: " + path.string());
    const size_t written = std::fwrite(data, 1, bytes, file);
    const int closed = std::fclose(file);
    if (closed != 0 || written != bytes)
        throw std::runtime_error("incomplete raw dump file: " + path.string());
}

using RawBuffers = std::array<std::vector<uint8_t>, gamevk::LightTargets::rawCount>;
using VerifyFn = std::function<bool(const RawBuffers&, std::string&)>;

struct EpochPlan
{
    const char* name;
    uint32_t slot;
    uint32_t width;
    uint32_t height;
    bool sampled;
    // Keep the scene plane in the shader-read layout into stageCopies() so
    // the staging exercises a plane the caller left sampled.
    bool keepSceneSampled;
    std::array<uint8_t, 4> albedo;
    std::array<float, 4> position;
    std::array<float, 4> accumSky;
    std::array<float, 4> scene;
    std::array<float, 4> accumWeather;
    std::array<float, 4> accumFinal; // contents after the simulated direct pass
};

VerifyFn verifyEpoch(const EpochPlan& plan)
{
    std::array<std::vector<uint8_t>, gamevk::LightTargets::rawCount> expected{};
    expected[kRawPosition] = expectedFp16(plan.width, plan.height, plan.position);
    expected[kRawAlbedo] = expectedRgba8(plan.width, plan.height, plan.albedo);
    expected[kRawAccum] = expectedFp16(plan.width, plan.height, plan.accumFinal);
    expected[kRawScene] = expectedFp16(plan.width, plan.height, plan.scene);
    expected[kRawSky] = expectedFp16(plan.width, plan.height, plan.accumSky);
    expected[kRawWeather] = expectedFp16(plan.width, plan.height, plan.accumWeather);
    const std::string prefix = plan.name;
    return [prefix, expected](const RawBuffers& raw, std::string& err) {
        static constexpr const char* kNames[gamevk::LightTargets::rawCount] = {
            "position", "albedo", "accum", "scene", "sky", "weather"};
        for (uint32_t i = 0; i < gamevk::LightTargets::rawCount; ++i)
        {
            if (!expectRaw(prefix + " " + kNames[i], raw[i], expected[i], err))
                return false;
        }
        return true;
    };
}

VkClearValue clearF(float r, float g, float b, float a)
{
    VkClearValue clear{};
    clear.color.float32[0] = r;
    clear.color.float32[1] = g;
    clear.color.float32[2] = b;
    clear.color.float32[3] = a;
    return clear;
}

void writeDump(const std::filesystem::path& root, const vkwsi::Frame& frame, const RawBuffers& raw)
{
    const std::filesystem::path dir = root / (L"f" + std::to_wstring(frame.serial));
    std::error_code ec;
    std::filesystem::create_directory(dir, ec);
    if (ec)
        throw std::runtime_error("cannot create dump folder " + dir.string());
    static constexpr const char* kFiles[gamevk::LightTargets::rawCount] = {
        "main.position.raw", "main.albedo.raw", "main.accum.raw",
        "main.scene.raw", "main.sky.raw", "main.weather.raw"};
    for (uint32_t i = 0; i < gamevk::LightTargets::rawCount; ++i)
        writeNew(dir / kFiles[i], raw[i].data(), raw[i].size());
}

// One render scope per clear group, loadOp CLEAR + storeOp STORE, no draws
// and no pipelines: the same dynamic-rendering clear pattern as the flat UI
// harness. LightTargets only supplies the attachment views.
void clearPlanesScope(VkCommandBuffer cmd, const gamevk::LightTargets& targets,
    VkExtent2D extent, const VkClearValue& albedo, const VkClearValue& position,
    const VkClearValue& accum, const VkClearValue& scene)
{
    const VkImageView views[4]{
        targets.view(gamevk::LightTargets::Plane::Albedo),
        targets.view(gamevk::LightTargets::Plane::Position),
        targets.view(gamevk::LightTargets::Plane::Accum),
        targets.view(gamevk::LightTargets::Plane::Scene),
    };
    const VkClearValue* clears[4]{&albedo, &position, &accum, &scene};
    VkRenderingAttachmentInfo attachments[4]{};
    for (uint32_t i = 0; i < 4; ++i)
    {
        attachments[i].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        attachments[i].imageView = views[i];
        attachments[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        attachments[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[i].clearValue = *clears[i];
    }
    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea.extent = extent;
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 4;
    rendering.pColorAttachments = attachments;
    vkCmdBeginRendering(cmd, &rendering);
    vkCmdEndRendering(cmd);
}

void clearAccumScope(VkCommandBuffer cmd, const gamevk::LightTargets& targets,
    VkExtent2D extent, const VkClearValue& accum)
{
    VkRenderingAttachmentInfo attachment{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    attachment.imageView = targets.view(gamevk::LightTargets::Plane::Accum);
    attachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.clearValue = accum;
    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea.extent = extent;
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &attachment;
    vkCmdBeginRendering(cmd, &rendering);
    vkCmdEndRendering(cmd);
}

vkwsi::Frame makeFrame(uint32_t slotIndex, uint64_t serial, uint32_t width, uint32_t height)
{
    vkwsi::Frame frame{};
    frame.cmd = VK_NULL_HANDLE;
    frame.image = VK_NULL_HANDLE;
    frame.view = VK_NULL_HANDLE;
    frame.extent = {width, height};
    frame.format = VK_FORMAT_UNDEFINED;
    frame.imageIndex = slotIndex;
    frame.slot = slotIndex;
    frame.serial = serial;
    return frame;
}

struct SlotRun
{
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    std::unique_ptr<gamevk::LightTargets> targets;
    bool pending = false;
    vkwsi::Frame frame{};
    VerifyFn verify;
};

class Harness
{
public:
    explicit Harness(vkwsi::Context& ctx) : ctx_(ctx)
    {
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        poolInfo.queueFamilyIndex = ctx_.family;
        vkRequire(vkCreateCommandPool(ctx_.device, &poolInfo, nullptr, &pool_), "vkCreateCommandPool");

        VkCommandBufferAllocateInfo cmdInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cmdInfo.commandPool = pool_;
        cmdInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cmdInfo.commandBufferCount = kSlotCount;
        std::array<VkCommandBuffer, kSlotCount> cmds{};
        vkRequire(vkAllocateCommandBuffers(ctx_.device, &cmdInfo, cmds.data()), "vkAllocateCommandBuffers");

        for (uint32_t i = 0; i < kSlotCount; ++i)
        {
            slots_[i].cmd = cmds[i];
            VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
            fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
            vkRequire(vkCreateFence(ctx_.device, &fenceInfo, nullptr, &slots_[i].fence), "vkCreateFence");
            slots_[i].targets = std::make_unique<gamevk::LightTargets>(ctx_.physical, ctx_.device, logCallback);
        }
    }

    ~Harness() { destroy(); }
    Harness(const Harness&) = delete;
    Harness& operator=(const Harness&) = delete;

    SlotRun& slot(uint32_t index) { return slots_[index]; }
    uint64_t nextSerial() { return nextSerial_++; }
    uint32_t submitted() const { return submitted_; }

    // Records and submits one epoch on plan.slot. The previous epoch of the
    // slot is fenced, waited and drained first (caller-owned retirement, the
    // same discipline the presenter applies).
    bool submit(const EpochPlan& plan, VerifyFn verify, std::string& failureMsg)
    {
        SlotRun& slot = slots_[plan.slot];
        if (!drainSlot(plan.slot, failureMsg))
            return false;

        vkRequire(vkResetFences(ctx_.device, 1, &slot.fence), "vkResetFences");
        vkRequire(vkResetCommandBuffer(slot.cmd, 0), "vkResetCommandBuffer");
        VkCommandBufferBeginInfo beginInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkRequire(vkBeginCommandBuffer(slot.cmd, &beginInfo), "vkBeginCommandBuffer");

        vkwsi::Frame frame{};
        frame.cmd = slot.cmd;
        frame.image = VK_NULL_HANDLE; // offscreen harness: no swapchain image
        frame.view = VK_NULL_HANDLE;
        frame.extent = {plan.width, plan.height};
        frame.format = VK_FORMAT_UNDEFINED;
        frame.imageIndex = plan.slot;
        frame.slot = plan.slot;
        frame.serial = nextSerial();

        slot.targets->prepare(frame, plan.width, plan.height, plan.sampled);
        slot.targets->beginFrame(slot.cmd);

        const VkClearValue albedoClear = clearF(
            plan.albedo[0] / 255.0f, plan.albedo[1] / 255.0f, plan.albedo[2] / 255.0f,
            plan.albedo[3] / 255.0f);
        clearPlanesScope(slot.cmd, *slot.targets, frame.extent, albedoClear,
            clearF(plan.position[0], plan.position[1], plan.position[2], plan.position[3]),
            clearF(plan.accumSky[0], plan.accumSky[1], plan.accumSky[2], plan.accumSky[3]),
            clearF(plan.scene[0], plan.scene[1], plan.scene[2], plan.scene[3]));

        if (plan.sampled)
        {
            // Submitted tracked-transition exercise on a sampled epoch: the
            // scene plane goes sampled and, unless the plan keeps it sampled,
            // back; no intervening shader is needed. Keeping it sampled drives
            // the shader-read path through snapshot()/stageCopies().
            slot.targets->toSampled(slot.cmd, gamevk::LightTargets::Plane::Scene);
            if (!plan.keepSceneSampled)
                slot.targets->toAttachment(slot.cmd, gamevk::LightTargets::Plane::Scene);
            // Sky draw happened (accum holds sky radiance): snapshot now.
            slot.targets->snapshot(slot.cmd, gamevk::LightTargets::Snapshot::Sky);
            // Weather/cloud pass rewrites accum before the direct pass.
            clearAccumScope(slot.cmd, *slot.targets, frame.extent,
                clearF(plan.accumWeather[0], plan.accumWeather[1], plan.accumWeather[2],
                    plan.accumWeather[3]));
            slot.targets->snapshot(slot.cmd, gamevk::LightTargets::Snapshot::Weather);
            // Simulated direct-pass result, then the end-of-frame staging.
            clearAccumScope(slot.cmd, *slot.targets, frame.extent,
                clearF(plan.accumFinal[0], plan.accumFinal[1], plan.accumFinal[2],
                    plan.accumFinal[3]));
            slot.targets->stageCopies(frame, slot.cmd);
        }
        else
        {
            // Unsampled duplicate clear: the four-plane scope above already
            // cleared accum and this scope clears it again. Dynamic rendering
            // never orders two rendering scopes writing the same attachment,
            // so record the explicit colour->colour WAW / load ordering
            // barrier first.
            slot.targets->toAttachment(slot.cmd, gamevk::LightTargets::Plane::Accum);
            clearAccumScope(slot.cmd, *slot.targets, frame.extent,
                clearF(plan.accumFinal[0], plan.accumFinal[1], plan.accumFinal[2],
                    plan.accumFinal[3]));
            // Leave the scene plane sampled across the epoch boundary: the
            // next epoch's beginFrame() must bring it back to the attachment
            // layout (the display path samples the scene plane this way).
            slot.targets->toSampled(slot.cmd, gamevk::LightTargets::Plane::Scene);
        }

        vkRequire(vkEndCommandBuffer(slot.cmd), "vkEndCommandBuffer");
        VkCommandBufferSubmitInfo cmdSubmit{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        cmdSubmit.commandBuffer = slot.cmd;
        VkSubmitInfo2 submitInfo{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        submitInfo.commandBufferInfoCount = 1;
        submitInfo.pCommandBufferInfos = &cmdSubmit;
        vkRequire(vkQueueSubmit2(ctx_.queue, 1, &submitInfo, slot.fence), "vkQueueSubmit2");

        // Only a sampled epoch stages a capture for drain(): marking an
        // unsampled epoch pending would make the slot's next drain attempt a
        // read against a frame the targets no longer own (stale serial once
        // the slot is rebound).
        slot.pending = plan.sampled;
        slot.frame = frame;
        slot.verify = std::move(verify);
        ++submitted_;
        return true;
    }

    // Waits both slot fences and drains every pending capture. Caller-owned
    // waits; the class itself never waits.
    bool drainAll(std::string& failureMsg)
    {
        for (uint32_t i = 0; i < kSlotCount; ++i)
        {
            if (!drainSlot(i, failureMsg))
                return false;
        }
        return true;
    }

    void destroy()
    {
        if (ctx_.device)
            vkDeviceWaitIdle(ctx_.device);
        for (auto& slot : slots_)
        {
            slot.targets.reset(); // device idle: retirement precondition held
            if (ctx_.device && slot.fence)
                vkDestroyFence(ctx_.device, slot.fence, nullptr);
            slot.fence = VK_NULL_HANDLE;
            slot.cmd = VK_NULL_HANDLE;
            slot.pending = false;
        }
        if (ctx_.device && pool_)
            vkDestroyCommandPool(ctx_.device, pool_, nullptr);
        pool_ = VK_NULL_HANDLE;
    }

    // Optional main.*.raw dump root; empty disables dumping.
    static std::filesystem::path g_dumpRoot;

private:
    bool drainSlot(uint32_t index, std::string& failureMsg)
    {
        SlotRun& slot = slots_[index];
        // The fence wait is unconditional: every slot's previous submission
        // is retired even when its epoch staged nothing (unsampled), so a
        // rebound slot never resets a fence that is still in flight.
        vkRequire(vkWaitForFences(ctx_.device, 1, &slot.fence, VK_TRUE, kFenceTimeoutNs),
            "vkWaitForFences");
        if (!slot.pending)
            return true;

        RawBuffers raw{};
        slot.targets->drain(slot.frame, raw);
        bool ok = true;
        if (slot.verify)
            ok = slot.verify(raw, failureMsg);
        if (ok && !g_dumpRoot.empty())
            writeDump(g_dumpRoot, slot.frame, raw);

        slot.pending = false;
        slot.verify = nullptr;
        return ok;
    }

    vkwsi::Context& ctx_;
    VkCommandPool pool_ = VK_NULL_HANDLE;
    std::array<SlotRun, kSlotCount> slots_{};
    uint64_t nextSerial_ = 0;
    uint32_t submitted_ = 0;
};

// RAII plumbing for the probe command buffer: pool, one primary command
// buffer and a fence. submitAndWait() ends the recording, submits on the
// caller's queue and waits the probe's own fence, so any later drain() reads
// only bytes a real submission wrote. The destructor never ends a recording
// (an exception mid-recording leaves the buffer unended and simply destroys
// the pool) and frees fence first, then the pool; both are safe once nothing
// is pending.
class ProbeGpu
{
public:
    ProbeGpu(VkDevice device, uint32_t family) : device_(device)
    {
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        poolInfo.queueFamilyIndex = family;
        vkRequire(vkCreateCommandPool(device, &poolInfo, nullptr, &pool_), "vkCreateCommandPool(probe)");
        VkCommandBufferAllocateInfo cmdInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cmdInfo.commandPool = pool_;
        cmdInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cmdInfo.commandBufferCount = 1;
        vkRequire(vkAllocateCommandBuffers(device, &cmdInfo, &cmd_), "vkAllocateCommandBuffers(probe)");
        VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        vkRequire(vkCreateFence(device, &fenceInfo, nullptr, &fence_), "vkCreateFence(probe)");
    }

    ~ProbeGpu()
    {
        // Exception-path guard: never destroy a fence or a command pool that
        // still has a pending submission (best effort; on the success path
        // submitAndWait already left nothing pending).
        if (submitted_ && fence_)
            vkWaitForFences(device_, 1, &fence_, VK_TRUE, kFenceTimeoutNs);
        if (fence_)
            vkDestroyFence(device_, fence_, nullptr);
        if (pool_)
            vkDestroyCommandPool(device_, pool_, nullptr);
    }
    ProbeGpu(const ProbeGpu&) = delete;
    ProbeGpu& operator=(const ProbeGpu&) = delete;

    VkCommandBuffer cmd() const { return cmd_; }

    void beginRecord()
    {
        VkCommandBufferBeginInfo beginInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkRequire(vkBeginCommandBuffer(cmd_, &beginInfo), "vkBeginCommandBuffer(probe)");
        recording_ = true;
    }

    // Starts a new recording after a completed submitAndWait(): explicit reset
    // (the pool allows it) because a one-time-submit buffer is not
    // restartable by vkBeginCommandBuffer alone.
    void rearm()
    {
        vkRequire(vkResetCommandBuffer(cmd_, 0), "vkResetCommandBuffer(probe)");
        beginRecord();
    }

    void submitAndWait(VkQueue queue)
    {
        if (recording_)
        {
            vkRequire(vkEndCommandBuffer(cmd_), "vkEndCommandBuffer(probe)");
            recording_ = false;
        }
        vkRequire(vkResetFences(device_, 1, &fence_), "vkResetFences(probe)");
        VkCommandBufferSubmitInfo cmdSubmit{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        cmdSubmit.commandBuffer = cmd_;
        VkSubmitInfo2 submitInfo{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        submitInfo.commandBufferInfoCount = 1;
        submitInfo.pCommandBufferInfos = &cmdSubmit;
        vkRequire(vkQueueSubmit2(queue, 1, &submitInfo, fence_), "vkQueueSubmit2(probe)");
        submitted_ = true;
        vkRequire(vkWaitForFences(device_, 1, &fence_, VK_TRUE, kFenceTimeoutNs),
            "vkWaitForFences(probe)");
        submitted_ = false;
    }

private:
    VkDevice device_ = VK_NULL_HANDLE;
    VkCommandPool pool_ = VK_NULL_HANDLE;
    VkCommandBuffer cmd_ = VK_NULL_HANDLE;
    VkFence fence_ = VK_NULL_HANDLE;
    bool recording_ = false;
    bool submitted_ = false;
};

std::filesystem::path Harness::g_dumpRoot;

} // namespace

int main(int argc, char** argv)
{
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--dump")
        {
            if (i + 1 >= argc)
            {
                std::cerr << "Error: --dump requires an empty absolute directory\n";
                return 2;
            }
            Harness::g_dumpRoot = argv[++i];
        }
        else
        {
            std::cerr << "Unknown argument: " << arg << "\n";
            return 2;
        }
    }
    if (!Harness::g_dumpRoot.empty())
    {
        std::error_code ec;
        if (!std::filesystem::is_directory(Harness::g_dumpRoot, ec) ||
            !std::filesystem::is_empty(Harness::g_dumpRoot, ec))
        {
            std::cerr << "Error: --dump requires an existing empty directory\n";
            return 2;
        }
    }

    // The self-check runs before any Vulkan context exists; it must never
    // abort the process uncaught. Report and exit on failure instead.
    try
    {
        selfCheckHalfEncoder();
    }
    catch (const std::exception& ex)
    {
        std::cerr << "FAIL: half encoder self-check: " << ex.what() << "\n";
        return 1;
    }

    vkwsi::Context ctx;
    vkwsi::Context::Options opts;
    opts.validation = true; // layer + synchronization validation
    opts.gpu = -1;
    opts.log = [](const std::string& msg) { std::cout << "[vkwsi] " << msg << "\n"; };

    if (!ctx.create(opts))
    {
        std::cerr << "vkwsi::Context::create failed: " << ctx.error() << "\n";
        return 1;
    }
    if (!ctx.validationActive)
    {
        std::cerr << "Validation layer is not active\n";
        ctx.destroy();
        return 1;
    }

    const bool validationWasActive = ctx.validationActive;
    int exitCode = 0;
    std::string failureMsg;
    uint32_t totalEpochs = 0;
    try
    {
        Harness harness(ctx);
        // Keep the reported epoch count accurate on every early-failure path:
        // mirror submitted_ out after each submit instead of only after the
        // final drain.
        auto submitEpoch = [&](const EpochPlan& plan, VerifyFn verify) {
            if (!harness.submit(plan, std::move(verify), failureMsg))
            {
                totalEpochs = harness.submitted();
                throw std::runtime_error(std::string(plan.name) + " submit failed: " + failureMsg);
            }
            totalEpochs = harness.submitted();
        };

        // Null handle rejection: both constructions fail before any Vulkan
        // call is made with the null handle (the device is checked first).
        mustThrow([&] { gamevk::LightTargets bad(ctx.physical, VK_NULL_HANDLE, logCallback); },
            "Vulkan LightTargets requires a valid device");
        mustThrow([&] { gamevk::LightTargets bad(VK_NULL_HANDLE, ctx.device, logCallback); },
            "Vulkan LightTargets requires a valid physical device");
        mustThrow([&] { gamevk::LightTargets bad(VK_NULL_HANDLE, VK_NULL_HANDLE, logCallback); },
            "Vulkan LightTargets requires a valid device");

        // ---- Epoch table ---------------------------------------------------
        // E1: first sampled epoch, slot 0, full six-plane verification with
        // above-white FP16 clears (2.5/4.0) and negative position channels.
        const EpochPlan e1{"E1", 0, kWidth, kHeight, true, false,
            {32, 192, 96, 255}, {1.5f, -0.75f, 4.0f, 2.5f},
            {2.5f, 2.5f, 2.5f, 2.5f}, {4.0f, 4.0f, 4.0f, 4.0f},
            {1.0f, 1.0f, 1.0f, 1.0f}, {0.5f, 0.5f, 0.5f, 0.5f}};
        // E2: second slot pending while slot 0 is pending.
        const EpochPlan e2{"E2", 1, kWidth, kHeight, true, false,
            {255, 0, 128, 7}, {1000.0f, 0.25f, 65504.0f, -2.0f},
            {0.25f, 0.25f, 0.25f, 0.25f}, {16.0f, 16.0f, 16.0f, 16.0f},
            {6.0f, 6.0f, 6.0f, 6.0f}, {3.0f, 3.0f, 3.0f, 3.0f}};
        // E3: same-size reuse of slot 0 (planes and readbacks retained).
        const EpochPlan e3{"E3", 0, kWidth, kHeight, true, false,
            {200, 100, 50, 0}, {0.5f, 0.0f, -0.75f, 12.5f},
            {4.0f, 4.0f, 4.0f, 4.0f}, {2.5f, 2.5f, 2.5f, 2.5f},
            {0.125f, 0.125f, 0.125f, 0.125f}, {6.0f, 6.0f, 6.0f, 6.0f}};
        // E4: non-sampled frame on slot 1 (no snapshots, no staging, no read).
        const EpochPlan e4{"E4", 1, kWidth, kHeight, false, false,
            {1, 2, 3, 4}, {0.0f, 0.0f, 0.0f, 0.0f},
            {0.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 0.0f},
            {0.0f, 0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f}};
        // E5: sampled again on slot 1 after the non-sampled epoch.
        const EpochPlan e5{"E5", 1, kWidth, kHeight, true, true,
            {90, 170, 10, 250}, {8.0f, 5.0f, 3.0f, 1.0f},
            {5.0f, 5.0f, 5.0f, 5.0f}, {0.5f, 0.5f, 0.5f, 0.5f},
            {2.0f, 2.0f, 2.0f, 2.0f}, {8.0f, 8.0f, 8.0f, 8.0f}};
        // E6: resize slot 0 down to 33x17 (all-zero sky snapshot plane).
        const EpochPlan e6{"E6", 0, kSmallWidth, kSmallHeight, true, false,
            {64, 32, 16, 8}, {32.0f, 2.5f, 1.0f, 0.25f},
            {0.0f, 0.0f, 0.0f, 0.0f}, {12.5f, 12.5f, 12.5f, 12.5f},
            {1.0f, 1.0f, 1.0f, 1.0f}, {2.0f, 2.0f, 2.0f, 2.0f}};
        // E7: resize back up to 97x19, above-white boundary values.
        const EpochPlan e7{"E7", 0, kWidth, kHeight, true, false,
            {255, 255, 255, 255}, {65504.0f, 12.5f, 1000.0f, 16.0f},
            {12.5f, 12.5f, 12.5f, 12.5f}, {0.125f, 0.125f, 0.125f, 0.125f},
            {1000.0f, 1000.0f, 1000.0f, 1000.0f}, {32.0f, 32.0f, 32.0f, 32.0f}};

        submitEpoch(e1, verifyEpoch(e1));
        {
            const SlotRun& s0 = harness.slot(0);
            if (!checkCond(s0.targets->slot() == 0 && s0.targets->sampled() &&
                    s0.targets->pending() && s0.targets->matches(kWidth, kHeight) &&
                    s0.targets->width() == kWidth && s0.targets->height() == kHeight,
                    "E1 accessor mismatch", failureMsg))
                throw std::runtime_error(failureMsg);
        }

        submitEpoch(e2, verifyEpoch(e2));

        submitEpoch(e3, verifyEpoch(e3));

        submitEpoch(e4, nullptr);
        {
            // Slot 1 is now in its non-sampled epoch: read-only guards first.
            const SlotRun& s1 = harness.slot(1);
            if (!checkCond(!s1.targets->sampled() && !s1.targets->pending(),
                    "E4 epoch should be non-sampled and unstaged", failureMsg))
                throw std::runtime_error(failureMsg);

            // Probe plumbing declared before the probe targets, so scope
            // destruction frees the targets first (their own fence has been
            // waited by then) and the plumbing last.
            ProbeGpu probeGpu(ctx.device, ctx.family);

            // Non-sampled guards: snapshot, stage and read are all rejected
            // before anything is recorded.
            if (!expectThrows([&] {
                    s1.targets->snapshot(probeGpu.cmd(), gamevk::LightTargets::Snapshot::Sky);
                }, "Vulkan LightTargets snapshot on non-sampled frame", failureMsg))
                throw std::runtime_error(failureMsg);
            if (!expectThrows([&] {
                    s1.targets->stageCopies(s1.frame, probeGpu.cmd());
                }, "Vulkan LightTargets stage on non-sampled frame", failureMsg))
                throw std::runtime_error(failureMsg);
            {
                RawBuffers raw{};
                if (!expectThrows([&] {
                        s1.targets->drain(s1.frame, raw);
                    }, "Vulkan LightTargets drain before staged capture", failureMsg))
                    throw std::runtime_error(failureMsg);
            }

            // Fresh probe instance: unbound guards, then a complete recorded
            // epoch that is ended, submitted and fence-waited before any
            // drain or reset touches it.
            gamevk::LightTargets probe(ctx.physical, ctx.device, logCallback);
            probeGpu.beginRecord();
            {
                RawBuffers raw{};
                if (!expectThrows([&] {
                        probe.drain(makeFrame(2, harness.nextSerial(), kWidth, kHeight), raw);
                    }, "Vulkan LightTargets drain before prepare", failureMsg))
                    throw std::runtime_error(failureMsg);
                if (!expectThrows([&] { probe.beginFrame(probeGpu.cmd()); },
                        "Vulkan LightTargets beginFrame before prepare", failureMsg))
                    throw std::runtime_error(failureMsg);
                if (!expectThrows([&] {
                        probe.snapshot(probeGpu.cmd(), gamevk::LightTargets::Snapshot::Sky);
                    }, "Vulkan LightTargets snapshot before prepare", failureMsg))
                    throw std::runtime_error(failureMsg);
                if (!expectThrows([&] { (void)probe.view(gamevk::LightTargets::Plane::Albedo); },
                        "Vulkan LightTargets view before prepare", failureMsg))
                    throw std::runtime_error(failureMsg);

                const vkwsi::Frame probeFrame = makeFrame(2, harness.nextSerial(), kWidth, kHeight);
                probe.prepare(probeFrame, kWidth, kHeight, true);
                if (!checkCond(probe.slot() == 2 && probe.sampled() && !probe.pending(),
                        "probe epoch should be bound and sampled", failureMsg))
                    throw std::runtime_error(failureMsg);

                // Pre-begin misuse: the fresh planes sit in the
                // UNDEFINED tracked layout until beginFrame(), so both
                // transition helpers must reject before recording.
                if (!expectThrows([&] {
                        probe.toAttachment(probeGpu.cmd(), gamevk::LightTargets::Plane::Scene);
                    }, "Vulkan LightTargets toAttachment in unexpected tracked layout", failureMsg))
                    throw std::runtime_error(failureMsg);
                if (!expectThrows([&] {
                        probe.toSampled(probeGpu.cmd(), gamevk::LightTargets::Plane::Scene);
                    }, "Vulkan LightTargets toSampled in unexpected tracked layout", failureMsg))
                    throw std::runtime_error(failureMsg);

                probe.beginFrame(probeGpu.cmd());
                // A second begin in the same epoch is rejected.
                if (!expectThrows([&] { probe.beginFrame(probeGpu.cmd()); },
                        "Vulkan LightTargets beginFrame already recorded for this epoch", failureMsg))
                    throw std::runtime_error(failureMsg);
                // Null command buffers and invalid planes are rejected before
                // anything is recorded or mutated (the sky snapshot below must
                // still be available afterwards).
                mustThrow([&] { probe.beginFrame(VK_NULL_HANDLE); },
                    "Vulkan LightTargets beginFrame without a command buffer");
                mustThrow([&] { probe.toSampled(VK_NULL_HANDLE, gamevk::LightTargets::Plane::Scene); },
                    "Vulkan LightTargets toSampled without a command buffer");
                mustThrow([&] { probe.toAttachment(VK_NULL_HANDLE, gamevk::LightTargets::Plane::Scene); },
                    "Vulkan LightTargets toAttachment without a command buffer");
                mustThrow([&] { probe.snapshot(VK_NULL_HANDLE, gamevk::LightTargets::Snapshot::Sky); },
                    "Vulkan LightTargets snapshot without a command buffer");
                mustThrow([&] { probe.stageCopies(makeFrame(2, 0, kWidth, kHeight), VK_NULL_HANDLE); },
                    "Vulkan LightTargets stage without a command buffer");
                mustThrow([&] {
                        probe.toSampled(probeGpu.cmd(), static_cast<gamevk::LightTargets::Plane>(9u));
                    }, "Vulkan LightTargets invalid plane");
                mustThrow([&] {
                        probe.toAttachment(probeGpu.cmd(), static_cast<gamevk::LightTargets::Plane>(9u));
                    }, "Vulkan LightTargets invalid plane");
                mustThrow([&] { (void)probe.view(static_cast<gamevk::LightTargets::Plane>(9u)); },
                    "Vulkan LightTargets invalid plane");

                // The WAW / load-ordering helper records on a plane already in
                // the attachment layout.
                probe.toAttachment(probeGpu.cmd(), gamevk::LightTargets::Plane::Scene);

                // Snapshot order guards.
                if (!expectThrows([&] {
                        probe.snapshot(probeGpu.cmd(), gamevk::LightTargets::Snapshot::Weather);
                    }, "Vulkan LightTargets snapshots must be recorded sky then weather", failureMsg))
                    throw std::runtime_error(failureMsg);
                if (!expectThrows([&] {
                        probe.snapshot(probeGpu.cmd(), static_cast<gamevk::LightTargets::Snapshot>(7u));
                    }, "Vulkan LightTargets invalid snapshot", failureMsg))
                    throw std::runtime_error(failureMsg);
                probe.snapshot(probeGpu.cmd(), gamevk::LightTargets::Snapshot::Sky);
                if (!expectThrows([&] {
                        probe.snapshot(probeGpu.cmd(), gamevk::LightTargets::Snapshot::Sky);
                    }, "Vulkan LightTargets snapshot already recorded", failureMsg))
                    throw std::runtime_error(failureMsg);

                // Metadata guards that must not disturb the bound epoch.
                if (!expectThrows([&] { probe.prepare(probeFrame, 0u, kHeight, true); },
                        "Vulkan LightTargets invalid extent", failureMsg))
                    throw std::runtime_error(failureMsg);
                if (!expectThrows([&] { probe.prepare(probeFrame, kWidth, 0u, true); },
                        "Vulkan LightTargets invalid extent", failureMsg))
                    throw std::runtime_error(failureMsg);
                if (!expectThrows([&] {
                        probe.prepare(probeFrame, gamevk::LightTargets::maxDimension + 1u, 1u, true);
                    }, "Vulkan LightTargets invalid extent", failureMsg))
                    throw std::runtime_error(failureMsg);
                if (!expectThrows([&] { probe.prepare(probeFrame, 5000u, 7000u, true); },
                        "Vulkan LightTargets invalid extent", failureMsg))
                    throw std::runtime_error(failureMsg);
                {
                    const vkwsi::Frame mismatch =
                        makeFrame(2, harness.nextSerial(), kWidth + 1u, kHeight);
                    if (!expectThrows([&] { probe.prepare(mismatch, kWidth, kHeight, true); },
                            "Vulkan LightTargets extent mismatch with frame", failureMsg))
                        throw std::runtime_error(failureMsg);
                }
                {
                    const vkwsi::Frame otherSlot = makeFrame(3, harness.nextSerial(), kWidth, kHeight);
                    if (!expectThrows([&] { probe.prepare(otherSlot, kWidth, kHeight, true); },
                            "Vulkan LightTargets slot mismatch", failureMsg))
                        throw std::runtime_error(failureMsg);
                }
                if (!expectThrows([&] { probe.prepare(probeFrame, kWidth, kHeight, true); },
                        "Vulkan LightTargets serial already consumed by this slot", failureMsg))
                    throw std::runtime_error(failureMsg);
                {
                    const vkwsi::Frame olderSerial =
                        makeFrame(2, probeFrame.serial - 1u, kWidth, kHeight);
                    if (!expectThrows([&] { probe.prepare(olderSerial, kWidth, kHeight, true); },
                            "Vulkan LightTargets serial already consumed by this slot", failureMsg))
                        throw std::runtime_error(failureMsg);
                }

                // Stage without both snapshots must fail closed before recording.
                if (!expectThrows([&] { probe.stageCopies(probeFrame, probeGpu.cmd()); },
                        "Vulkan LightTargets stage requires both sky and weather snapshots",
                        failureMsg))
                    throw std::runtime_error(failureMsg);
                probe.snapshot(probeGpu.cmd(), gamevk::LightTargets::Snapshot::Weather);
                // Layout roundtrip on the scene plane before staging; a
                // second toSampled from the shader-read layout is rejected and
                // the roundtrip leaves the plane recordable for staging.
                probe.toSampled(probeGpu.cmd(), gamevk::LightTargets::Plane::Scene);
                if (!expectThrows([&] {
                        probe.toSampled(probeGpu.cmd(), gamevk::LightTargets::Plane::Scene);
                    }, "Vulkan LightTargets toSampled in unexpected tracked layout", failureMsg))
                    throw std::runtime_error(failureMsg);
                probe.toAttachment(probeGpu.cmd(), gamevk::LightTargets::Plane::Scene);
                probe.stageCopies(probeFrame, probeGpu.cmd());
                if (!checkCond(probe.pending(), "probe stage should mark pending", failureMsg))
                    throw std::runtime_error(failureMsg);
                if (!expectThrows([&] { probe.stageCopies(probeFrame, probeGpu.cmd()); },
                        "Vulkan LightTargets capture already staged", failureMsg))
                    throw std::runtime_error(failureMsg);
                {
                    vkwsi::Frame wrongSerial = probeFrame;
                    wrongSerial.serial = harness.nextSerial();
                    if (!expectThrows([&] { probe.drain(wrongSerial, raw); },
                            "Vulkan LightTargets stale drain", failureMsg))
                        throw std::runtime_error(failureMsg);
                }
                // End the initialized recording, submit it and wait the
                // probe's own fence: every mapped byte drain() reads below was
                // written by a real submission, and reset() afterwards is
                // legitimate (nothing pending, instance idle).
                probeGpu.submitAndWait(ctx.queue);

                // The probe recorded no clears or draws, so plane contents are
                // undefined; the legitimate drain verifies the tight sizes.
                probe.drain(probeFrame, raw);
                if (!checkCond(!probe.pending() &&
                        raw[kRawPosition].size() == static_cast<size_t>(kWidth) * kHeight * 8u &&
                        raw[kRawAlbedo].size() == static_cast<size_t>(kWidth) * kHeight * 4u &&
                        raw[kRawAccum].size() == static_cast<size_t>(kWidth) * kHeight * 8u &&
                        raw[kRawScene].size() == static_cast<size_t>(kWidth) * kHeight * 8u &&
                        raw[kRawSky].size() == static_cast<size_t>(kWidth) * kHeight * 8u &&
                        raw[kRawWeather].size() == static_cast<size_t>(kWidth) * kHeight * 8u,
                        "probe drain produced wrong tight raw sizes", failureMsg))
                    throw std::runtime_error(failureMsg);
                if (!expectThrows([&] { probe.drain(probeFrame, raw); },
                        "Vulkan LightTargets drain before staged capture", failureMsg))
                    throw std::runtime_error(failureMsg);

                // Same-size reuse: the planes keep their attachment layout, so
                // only the per-epoch beginFrame() flag can reject helpers
                // called before it. Every rejection happens before anything
                // is recorded (the command buffer is not even recording).
                const vkwsi::Frame reuseFrame = makeFrame(2, harness.nextSerial(), kWidth, kHeight);
                probe.prepare(reuseFrame, kWidth, kHeight, true);
                if (!checkCond(probe.slot() == 2 && probe.sampled() && !probe.pending() &&
                        probe.matches(kWidth, kHeight),
                        "probe reuse epoch should be bound, sampled and same-size", failureMsg))
                    throw std::runtime_error(failureMsg);
                mustThrow([&] { probe.toSampled(probeGpu.cmd(), gamevk::LightTargets::Plane::Scene); },
                    "Vulkan LightTargets toSampled before beginFrame");
                mustThrow([&] { probe.toAttachment(probeGpu.cmd(), gamevk::LightTargets::Plane::Accum); },
                    "Vulkan LightTargets toAttachment before beginFrame");
                mustThrow([&] {
                        probe.snapshot(probeGpu.cmd(), gamevk::LightTargets::Snapshot::Sky);
                    }, "Vulkan LightTargets snapshot before beginFrame");
                mustThrow([&] { probe.stageCopies(reuseFrame, probeGpu.cmd()); },
                    "Vulkan LightTargets stage before beginFrame");
                // The rejections left the epoch usable: re-arm the recording
                // and run the complete positive path on the reused planes.
                probeGpu.rearm();
                probe.beginFrame(probeGpu.cmd());
                probe.toAttachment(probeGpu.cmd(), gamevk::LightTargets::Plane::Scene);
                probe.snapshot(probeGpu.cmd(), gamevk::LightTargets::Snapshot::Sky);
                probe.snapshot(probeGpu.cmd(), gamevk::LightTargets::Snapshot::Weather);
                probe.stageCopies(reuseFrame, probeGpu.cmd());
                probeGpu.submitAndWait(ctx.queue);
                probe.drain(reuseFrame, raw);
                if (!checkCond(!probe.pending() &&
                        raw[kRawPosition].size() == static_cast<size_t>(kWidth) * kHeight * 8u &&
                        raw[kRawAlbedo].size() == static_cast<size_t>(kWidth) * kHeight * 4u,
                        "probe reuse drain produced wrong tight raw sizes", failureMsg))
                    throw std::runtime_error(failureMsg);

                // reset() requires no pending capture; afterwards everything
                // is rejected again.
                probe.reset();
                if (!checkCond(probe.slot() == gamevk::LightTargets::kUnboundSlot &&
                        probe.width() == 0 && probe.height() == 0 && !probe.sampled(),
                        "probe reset should fully unbind", failureMsg))
                    throw std::runtime_error(failureMsg);
                if (!expectThrows([&] { probe.beginFrame(probeGpu.cmd()); },
                        "Vulkan LightTargets beginFrame before prepare", failureMsg))
                    throw std::runtime_error(failureMsg);
                if (!expectThrows([&] {
                        probe.snapshot(probeGpu.cmd(), gamevk::LightTargets::Snapshot::Sky);
                    }, "Vulkan LightTargets snapshot before prepare", failureMsg))
                    throw std::runtime_error(failureMsg);
            }

            // Probe cleanup is RAII: the probe targets die first (their own
            // fence has been waited), then the probeGpu fence and pool.

            // Slot-1 wrong-epoch guard: the current epoch is E4, so any other
            // serial is stale.
            {
                const vkwsi::Frame stale =
                    makeFrame(1, harness.slot(1).frame.serial + kSlotCount, kWidth, kHeight);
                RawBuffers raw{};
                if (!expectThrows([&] { harness.slot(1).targets->drain(stale, raw); },
                        "Vulkan LightTargets stale drain", failureMsg))
                    throw std::runtime_error(failureMsg);
            }

            // E4 staged nothing (unsampled), so retire it explicitly before
            // the reuse epoch below rebinds slot 1 with a newer serial:
            // drainAll fence-waits both slots, and neither the harness slot
            // nor the targets may still report a pending E4 capture.
            if (!harness.drainAll(failureMsg))
                throw std::runtime_error("E4 retirement drain failed: " + failureMsg);
            {
                const SlotRun& retired = harness.slot(1);
                if (!checkCond(!retired.pending && !retired.targets->pending(),
                        "E4 must leave no pending capture at harness or target", failureMsg))
                    throw std::runtime_error(failureMsg);
            }

            // Slot 1 left its scene plane sampled at the end of E4 (the others
            // sit in the attachment layout). A same-size reuse without
            // beginFrame() must reject the helpers on both kinds of reused
            // plane; nothing is recorded and E5 below then prepares the same
            // slot again with a newer serial.
            {
                const SlotRun& reused = harness.slot(1);
                const vkwsi::Frame reuseFrame =
                    makeFrame(1, harness.nextSerial(), kWidth, kHeight);
                reused.targets->prepare(reuseFrame, kWidth, kHeight, true);
                mustThrow([&] {
                        reused.targets->toAttachment(probeGpu.cmd(), gamevk::LightTargets::Plane::Scene);
                    }, "Vulkan LightTargets toAttachment before beginFrame");
                mustThrow([&] {
                        reused.targets->toAttachment(probeGpu.cmd(), gamevk::LightTargets::Plane::Albedo);
                    }, "Vulkan LightTargets toAttachment before beginFrame");
                mustThrow([&] {
                        reused.targets->toSampled(probeGpu.cmd(), gamevk::LightTargets::Plane::Position);
                    }, "Vulkan LightTargets toSampled before beginFrame");
                mustThrow([&] {
                        reused.targets->snapshot(probeGpu.cmd(), gamevk::LightTargets::Snapshot::Sky);
                    }, "Vulkan LightTargets snapshot before beginFrame");
                mustThrow([&] { reused.targets->stageCopies(reuseFrame, probeGpu.cmd()); },
                    "Vulkan LightTargets stage before beginFrame");
            }
        }

        submitEpoch(e5, verifyEpoch(e5));

        submitEpoch(e6, verifyEpoch(e6));
        {
            // E6 is staged and pending: every invalid reuse must preserve the
            // pending sample so the correct drain still succeeds afterwards.
            const SlotRun& s0 = harness.slot(0);
            const uint64_t pendingSerial = s0.frame.serial;
            if (!checkCond(s0.targets->pending() && s0.targets->matches(kSmallWidth, kSmallHeight),
                    "E6 should be pending at the small extent", failureMsg))
                throw std::runtime_error(failureMsg);
            if (!expectThrows([&] {
                    s0.targets->prepare(makeFrame(0, harness.nextSerial(), kWidth, kHeight),
                        kWidth, kHeight, true);
                }, "Vulkan LightTargets slot reused before pending sample was drained", failureMsg))
                throw std::runtime_error(failureMsg);
            if (!checkCond(s0.targets->pending() && s0.targets->serial() == pendingSerial,
                    "invalid reuse destroyed the pending sample", failureMsg))
                throw std::runtime_error(failureMsg);
            if (!expectThrows([&] {
                    s0.targets->prepare(makeFrame(0, harness.nextSerial(), 0u, kHeight), 0u, kHeight, true);
                }, "Vulkan LightTargets invalid extent", failureMsg))
                throw std::runtime_error(failureMsg);
            if (!checkCond(s0.targets->pending(), "invalid extent destroyed the pending sample",
                    failureMsg))
                throw std::runtime_error(failureMsg);
            {
                const vkwsi::Frame mismatch =
                    makeFrame(0, harness.nextSerial(), kSmallWidth + 1u, kSmallHeight);
                if (!expectThrows([&] { s0.targets->prepare(mismatch, kSmallWidth, kSmallHeight, true); },
                        "Vulkan LightTargets extent mismatch with frame", failureMsg))
                    throw std::runtime_error(failureMsg);
            }
            if (!checkCond(s0.targets->pending(), "extent mismatch destroyed the pending sample",
                    failureMsg))
                throw std::runtime_error(failureMsg);
            if (!expectThrows([&] { s0.targets->reset(); },
                    "Vulkan LightTargets reset while a capture is pending", failureMsg))
                throw std::runtime_error(failureMsg);
            if (!checkCond(s0.targets->pending(), "reset guard destroyed the pending sample", failureMsg))
                throw std::runtime_error(failureMsg);
            {
                const vkwsi::Frame wrongSerial =
                    makeFrame(0, harness.nextSerial(), kSmallWidth, kSmallHeight);
                RawBuffers raw{};
                if (!expectThrows([&] { s0.targets->drain(wrongSerial, raw); },
                        "Vulkan LightTargets stale drain", failureMsg))
                    throw std::runtime_error(failureMsg);
            }
            if (!checkCond(s0.targets->pending(), "stale drain consumed the pending sample", failureMsg))
                throw std::runtime_error(failureMsg);
        }

        submitEpoch(e7, verifyEpoch(e7));
        {
            const SlotRun& s0 = harness.slot(0);
            if (!checkCond(s0.targets->matches(kWidth, kHeight) && s0.targets->width() == kWidth &&
                    s0.targets->height() == kHeight,
                    "E7 should be resized back to 97x19", failureMsg))
                throw std::runtime_error(failureMsg);
        }

        if (!harness.drainAll(failureMsg))
            throw std::runtime_error("final drain failed: " + failureMsg);
        totalEpochs = harness.submitted();
        if (!checkCond(totalEpochs >= 7, "expected at least 7 submitted epochs", failureMsg))
            throw std::runtime_error(failureMsg);

        harness.destroy();
    }
    catch (const std::exception& ex)
    {
        failureMsg = std::string("Exception: ") + ex.what();
        exitCode = 1;
    }

    ctx.destroy();

    const unsigned valErrors = ctx.validationErrors.load();
    const unsigned valWarnings = ctx.validationWarnings.load();
    std::cout << "Epochs submitted: " << totalEpochs
              << ", validationErrors=" << valErrors
              << ", validationWarnings=" << valWarnings << "\n";
    // Guarded count check: the counters are only meaningful when the layer
    // was active (a missing layer already failed hard above).
    if (validationWasActive && (valErrors != 0 || valWarnings != 0))
    {
        std::cerr << "Vulkan validation/synchronization reported errors=" << valErrors
                  << " warnings=" << valWarnings << "\n";
        exitCode = 1;
    }

    if (exitCode != 0)
    {
        if (!failureMsg.empty())
            std::cerr << "FAIL: " << failureMsg << "\n";
        return exitCode;
    }

    std::cout << "PASS: all light-target checks succeeded (two slots, reuse, resize, "
                 "non-sampled, stale and pending guards, byte-exact raw planes)\n";
    return 0;
}

#endif // LIGHT_TARGETS_TEST_CPU_ONLY
