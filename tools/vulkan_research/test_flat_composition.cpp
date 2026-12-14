// N6.3 flat UI composition test by Gemini 4 Hydrogen (Medium), December 2026.
// N6.3 reticle diamond-exit endpoint coverage tests by Gemini 4 Hydrogen (Medium), December 2026.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "flat.h"
#include "level_ui.h"
#include "ui.h"
#include "vkwsi_context.h"

#include <vulkan/vk_enum_string_helper.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
constexpr uint32_t kWidth = 97;
constexpr uint32_t kHeight = 19;
constexpr uint64_t kFenceTimeoutNs = 10'000'000'000ULL;

enum class NegativeMode
{
    None,
    WrongAlpha,
    Reorder,
};

struct Rgba
{
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t a = 0;
};

constexpr Rgba kBlack{0, 0, 0, 255};
constexpr Rgba kGray128{128, 128, 128, 255};

void __cdecl logCallback(const char* fmt, ...)
{
    if (!fmt)
        return;
    std::array<char, 1024> buf{};
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf.data(), buf.size(), fmt, args);
    va_end(args);
    std::cout << "[flat] " << buf.data() << "\n";
}

uint32_t packColor(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    return (static_cast<uint32_t>(a) << 24) |
           (static_cast<uint32_t>(r) << 16) |
           (static_cast<uint32_t>(g) << 8) |
           static_cast<uint32_t>(b);
}

uint32_t packColor(Rgba c)
{
    return packColor(c.r, c.g, c.b, c.a);
}

uint8_t clampByte(double v)
{
    const double clamped = std::clamp(v, 0.0, 255.0);
    return static_cast<uint8_t>(std::lround(clamped));
}

Rgba blendOver(Rgba dst, Rgba src)
{
    const double aSrc = static_cast<double>(src.a) / 255.0;
    const double invA = 1.0 - aSrc;
    return Rgba{
        clampByte(static_cast<double>(src.r) * aSrc + static_cast<double>(dst.r) * invA),
        clampByte(static_cast<double>(src.g) * aSrc + static_cast<double>(dst.g) * invA),
        clampByte(static_cast<double>(src.b) * aSrc + static_cast<double>(dst.b) * invA),
        clampByte(static_cast<double>(src.a) + static_cast<double>(dst.a) * invA),
    };
}

Rgba modulateRgba(Rgba tex, Rgba vert)
{
    return Rgba{
        clampByte((static_cast<double>(tex.r) * static_cast<double>(vert.r)) / 255.0),
        clampByte((static_cast<double>(tex.g) * static_cast<double>(vert.g)) / 255.0),
        clampByte((static_cast<double>(tex.b) * static_cast<double>(vert.b)) / 255.0),
        clampByte((static_cast<double>(tex.a) * static_cast<double>(vert.a)) / 255.0),
    };
}

Rgba glyphRgba(Rgba tex, Rgba vert)
{
    return Rgba{
        vert.r,
        vert.g,
        vert.b,
        clampByte((static_cast<double>(tex.a) * static_cast<double>(vert.a)) / 255.0),
    };
}

Rgba inverseRgba(Rgba tex)
{
    return Rgba{
        tex.r,
        tex.g,
        tex.b,
        static_cast<uint8_t>(255u - tex.a),
    };
}

Rgba movieToRgba(uint8_t vByte, uint8_t uByte, uint8_t yByte, uint8_t vertAlpha)
{
    const double y = static_cast<double>(yByte) / 255.0;
    const double u = static_cast<double>(uByte) / 255.0;
    const double v = static_cast<double>(vByte) / 255.0;
    const double c = 1.16406;
    const double r = c * y + 1.59765 * v - 0.86961;
    const double g = c * y - 0.390625 * u - 0.8125 * v + 0.53076;
    const double b = c * y + 2.01562 * u - 1.0786;
    return Rgba{
        clampByte(r * 255.0),
        clampByte(g * 255.0),
        clampByte(b * 255.0),
        vertAlpha,
    };
}

std::shared_ptr<const level_ui::Image> makeSolidImage(uint32_t w, uint32_t h, Rgba px)
{
    auto img = std::make_shared<level_ui::Image>();
    img->width = w;
    img->height = h;
    img->rgba.resize(static_cast<size_t>(w) * h * 4u);
    for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i)
    {
        img->rgba[i * 4 + 0] = px.r;
        img->rgba[i * 4 + 1] = px.g;
        img->rgba[i * 4 + 2] = px.b;
        img->rgba[i * 4 + 3] = px.a;
    }
    img->hash = level_ui::hashBytes(img->rgba.data(), img->rgba.size());
    if (img->hash == 0)
        img->hash = 1;
    return img;
}

std::vector<level_ui::Vertex> makeQuad(float x0, float y0, float x1, float y1, Rgba color)
{
    const uint32_t c = packColor(color);
    const level_ui::Vertex v0{x0, y0, c, 0.5f, 0.5f};
    const level_ui::Vertex v1{x1, y0, c, 0.5f, 0.5f};
    const level_ui::Vertex v2{x1, y1, c, 0.5f, 0.5f};
    const level_ui::Vertex v3{x0, y1, c, 0.5f, 0.5f};
    return {v0, v1, v2, v0, v2, v3};
}

level_ui::Draw makeTexturedDraw(
    level_ui::Role role,
    bool shadow,
    std::array<int32_t, 4> clip,
    const std::string& name,
    std::shared_ptr<const level_ui::Image> image,
    std::vector<level_ui::Vertex> vertices)
{
    level_ui::Draw d;
    d.role = role;
    d.shadow = shadow;
    d.clip[0] = clip[0];
    d.clip[1] = clip[1];
    d.clip[2] = clip[2];
    d.clip[3] = clip[3];
    d.name = name;
    d.image = std::move(image);
    d.vertices = std::move(vertices);
    return d;
}

level_ui::Draw makeReticleLine(
    std::array<int32_t, 4> clip,
    float x0, float y0, float x1, float y1,
    Rgba color)
{
    level_ui::Draw d;
    d.role = level_ui::Role::Reticle;
    d.shadow = false;
    d.clip[0] = clip[0];
    d.clip[1] = clip[1];
    d.clip[2] = clip[2];
    d.clip[3] = clip[3];
    const uint32_t c = packColor(color);
    d.vertices = {
        level_ui::Vertex{x0, y0, c, 0.0f, 0.0f},
        level_ui::Vertex{x1, y1, c, 1.0f, 0.0f},
    };
    return d;
}

Rgba readPixel(const std::vector<uint8_t>& buf, uint32_t x, uint32_t y)
{
    const size_t idx = (static_cast<size_t>(y) * kWidth + x) * 4u;
    return Rgba{buf[idx + 0], buf[idx + 1], buf[idx + 2], buf[idx + 3]};
}

bool nearByte(uint8_t a, uint8_t b, int tol)
{
    return std::abs(static_cast<int>(a) - static_cast<int>(b)) <= tol;
}

bool checkPixel(
    const std::string& label,
    const std::vector<uint8_t>& buf,
    uint32_t x, uint32_t y,
    Rgba expected,
    int tol,
    std::string& errOut)
{
    const Rgba actual = readPixel(buf, x, y);
    if (!nearByte(actual.r, expected.r, tol) ||
        !nearByte(actual.g, expected.g, tol) ||
        !nearByte(actual.b, expected.b, tol) ||
        !nearByte(actual.a, expected.a, tol))
    {
        errOut = label + " pixel mismatch at (" + std::to_string(x) + "," + std::to_string(y) +
                 "): got (" + std::to_string(actual.r) + "," + std::to_string(actual.g) + "," +
                 std::to_string(actual.b) + "," + std::to_string(actual.a) + "), expected (" +
                 std::to_string(expected.r) + "," + std::to_string(expected.g) + "," +
                 std::to_string(expected.b) + "," + std::to_string(expected.a) + ") tol=" +
                 std::to_string(tol);
        return false;
    }
    return true;
}

bool checkRect(
    const std::string& label,
    const std::vector<uint8_t>& buf,
    uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1,
    Rgba expected,
    int tol,
    std::string& errOut)
{
    for (uint32_t y = y0; y < y1; ++y)
    {
        for (uint32_t x = x0; x < x1; ++x)
        {
            if (!checkPixel(label, buf, x, y, expected, tol, errOut))
                return false;
        }
    }
    return true;
}

bool checkFullBuffer(
    const std::string& label,
    const std::vector<uint8_t>& buf,
    Rgba expected,
    int tol,
    std::string& errOut)
{
    const size_t expectedBytes = static_cast<size_t>(kWidth) * kHeight * 4u;
    if (buf.size() != expectedBytes)
    {
        errOut = label + " buffer size mismatch: got " + std::to_string(buf.size()) +
                 ", expected " + std::to_string(expectedBytes);
        return false;
    }
    return checkRect(label, buf, 0, 0, kWidth, kHeight, expected, tol, errOut);
}

bool diamondExitCoversPixel(double x0, double y0, double x1, double y1, int px, int py)
{
    const double cx = static_cast<double>(px) + 0.5;
    const double cy = static_cast<double>(py) + 0.5;
    const double dx = x1 - x0;
    const double dy = y1 - y0;
    double tMin = 0.0;
    double tMax = 1.0;
    for (double sx : {-1.0, 1.0})
    {
        for (double sy : {-1.0, 1.0})
        {
            const double a = sx * dx + sy * dy;
            const double b = 0.5 - (sx * (x0 - cx) + sy * (y0 - cy));
            if (std::abs(a) < 1e-12)
            {
                if (b < 0.0)
                    return false;
            }
            else if (a > 0.0)
            {
                tMax = std::min(tMax, b / a);
            }
            else
            {
                tMin = std::max(tMin, b / a);
            }
        }
    }
    return tMin <= tMax && tMax < 1.0 - 1e-12 && (tMin < tMax || (tMin > 0.0 && tMax < 1.0));
}

bool checkDiamondExitLine(
    const std::string& label,
    const std::vector<uint8_t>& buf,
    float vx0, float vy0, float vx1, float vy1,
    Rgba fg, Rgba bg,
    std::string& errOut)
{
    const double sx0 = static_cast<double>(vx0) + 0.5;
    const double sy0 = static_cast<double>(vy0) + 0.5;
    const double sx1 = static_cast<double>(vx1) + 0.5;
    const double sy1 = static_cast<double>(vy1) + 0.5;
    for (uint32_t y = 0; y < kHeight; ++y)
    {
        for (uint32_t x = 0; x < kWidth; ++x)
        {
            const bool covered = diamondExitCoversPixel(sx0, sy0, sx1, sy1, static_cast<int>(x), static_cast<int>(y));
            if (!checkPixel(label, buf, x, y, covered ? fg : bg, 0, errOut))
                return false;
        }
    }
    return true;
}

void vkRequire(VkResult res, const char* op)
{
    if (res != VK_SUCCESS)
        throw std::runtime_error(std::string(op) + ": " + string_VkResult(res));
}

uint32_t findMemoryType(
    const VkPhysicalDeviceMemoryProperties& props,
    uint32_t typeBits,
    VkMemoryPropertyFlags required)
{
    for (uint32_t i = 0; i < props.memoryTypeCount; ++i)
    {
        if ((typeBits & (1u << i)) && (props.memoryTypes[i].propertyFlags & required) == required)
            return i;
    }
    throw std::runtime_error("no suitable Vulkan memory type");
}

struct OffscreenTarget
{
    VkDevice device = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    bool initialized = false;

    void create(VkPhysicalDevice physical, VkDevice dev, VkFormat fmt)
    {
        device = dev;
        format = fmt;

        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = fmt;
        info.extent = {kWidth, kHeight, 1};
        info.mipLevels = 1;
        info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        vkRequire(vkCreateImage(device, &info, nullptr, &image), "vkCreateImage(offscreen)");

        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(device, image, &req);
        VkPhysicalDeviceMemoryProperties memProps{};
        vkGetPhysicalDeviceMemoryProperties(physical, &memProps);

        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = req.size;
        alloc.memoryTypeIndex = findMemoryType(memProps, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        vkRequire(vkAllocateMemory(device, &alloc, nullptr, &memory), "vkAllocateMemory(offscreen)");
        vkRequire(vkBindImageMemory(device, image, memory, 0), "vkBindImageMemory(offscreen)");

        VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        viewInfo.image = image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = fmt;
        viewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkRequire(vkCreateImageView(device, &viewInfo, nullptr, &view), "vkCreateImageView(offscreen)");
    }

    void destroy()
    {
        if (!device)
            return;
        if (view)
            vkDestroyImageView(device, view, nullptr);
        if (image)
            vkDestroyImage(device, image, nullptr);
        if (memory)
            vkFreeMemory(device, memory, nullptr);
        view = VK_NULL_HANDLE;
        image = VK_NULL_HANDLE;
        memory = VK_NULL_HANDLE;
        device = VK_NULL_HANDLE;
        initialized = false;
    }

    ~OffscreenTarget() { destroy(); }
};

using VerifyFn = std::function<bool(const level_ui::Result&, std::string&)>;

struct SlotSync
{
    VkDevice device = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    OffscreenTarget bgraTarget;
    OffscreenTarget rgbaTarget;

    bool pending = false;
    bool sampled = false;
    vkwsi::Frame frame{};
    level_ui::Result result{};
    VerifyFn verify;

    void destroy()
    {
        bgraTarget.destroy();
        rgbaTarget.destroy();
        if (device && fence)
            vkDestroyFence(device, fence, nullptr);
        fence = VK_NULL_HANDLE;
        cmd = VK_NULL_HANDLE;
        device = VK_NULL_HANDLE;
    }

    ~SlotSync() { destroy(); }
};

void preClearTarget(VkCommandBuffer cmd, OffscreenTarget& target, Rgba bg)
{
    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.srcStageMask = target.initialized ? VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT : VK_PIPELINE_STAGE_2_NONE;
    barrier.srcAccessMask = target.initialized ? VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT : 0;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.oldLayout = target.initialized ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED;
    barrier.newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = target.image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};

    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cmd, &dep);
    target.initialized = true;

    VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    color.imageView = target.view;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.clearValue.color.float32[0] = static_cast<float>(bg.r) / 255.0f;
    color.clearValue.color.float32[1] = static_cast<float>(bg.g) / 255.0f;
    color.clearValue.color.float32[2] = static_cast<float>(bg.b) / 255.0f;
    color.clearValue.color.float32[3] = static_cast<float>(bg.a) / 255.0f;

    VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
    rendering.renderArea.extent = {kWidth, kHeight};
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &color;
    vkCmdBeginRendering(cmd, &rendering);
    vkCmdEndRendering(cmd);
}

class Harness
{
public:
    Harness(vkwsi::Context& ctx, gamevk::Flat& flat, bool runGuardProbes)
        : ctx_(ctx), flat_(flat), runGuardProbes_(runGuardProbes)
    {
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        poolInfo.queueFamilyIndex = ctx_.family;
        vkRequire(vkCreateCommandPool(ctx_.device, &poolInfo, nullptr, &pool_), "vkCreateCommandPool");

        VkCommandBufferAllocateInfo cmdInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cmdInfo.commandPool = pool_;
        cmdInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cmdInfo.commandBufferCount = gamevk::Ui::slotCount + 1;
        std::array<VkCommandBuffer, gamevk::Ui::slotCount + 1> cmds{};
        vkRequire(vkAllocateCommandBuffers(ctx_.device, &cmdInfo, cmds.data()), "vkAllocateCommandBuffers");
        probeCmd_ = cmds[gamevk::Ui::slotCount];

        for (uint32_t i = 0; i < gamevk::Ui::slotCount; ++i)
        {
            slots_[i].device = ctx_.device;
            slots_[i].cmd = cmds[i];
            VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
            fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
            vkRequire(vkCreateFence(ctx_.device, &fenceInfo, nullptr, &slots_[i].fence), "vkCreateFence");
            slots_[i].bgraTarget.create(ctx_.physical, ctx_.device, VK_FORMAT_B8G8R8A8_UNORM);
            slots_[i].rgbaTarget.create(ctx_.physical, ctx_.device, VK_FORMAT_R8G8B8A8_UNORM);
        }
    }

    ~Harness()
    {
        destroy();
    }

    Harness(const Harness&) = delete;
    Harness& operator=(const Harness&) = delete;

    void destroy()
    {
        if (ctx_.device)
            vkDeviceWaitIdle(ctx_.device);
        for (auto& s : slots_)
            s.destroy();
        if (ctx_.device && pool_)
            vkDestroyCommandPool(ctx_.device, pool_, nullptr);
        probeCmd_ = VK_NULL_HANDLE;
        pool_ = VK_NULL_HANDLE;
    }

    bool submit(
        VkFormat format,
        Rgba preClearBg,
        level_ui::Frame ui,
        VerifyFn verify,
        std::string& failureMsg)
    {
        ui.deviceFrame = nextDeviceFrame_++;
        ui.width = kWidth;
        ui.height = kHeight;

        const uint32_t slotIdx = static_cast<uint32_t>(nextSerial_ % gamevk::Ui::slotCount);
        SlotSync& slot = slots_[slotIdx];

        if (!drainSlot(slot, failureMsg))
            return false;

        vkRequire(vkResetFences(ctx_.device, 1, &slot.fence), "vkResetFences");
        vkRequire(vkResetCommandBuffer(slot.cmd, 0), "vkResetCommandBuffer");

        VkCommandBufferBeginInfo beginInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkRequire(vkBeginCommandBuffer(slot.cmd, &beginInfo), "vkBeginCommandBuffer");

        OffscreenTarget& target = (format == VK_FORMAT_B8G8R8A8_UNORM) ? slot.bgraTarget : slot.rgbaTarget;
        preClearTarget(slot.cmd, target, preClearBg);

        vkwsi::Frame wf{};
        wf.cmd = slot.cmd;
        wf.image = target.image;
        wf.view = target.view;
        wf.extent = {kWidth, kHeight};
        wf.format = format;
        wf.imageIndex = slotIdx;
        wf.slot = slotIdx;
        wf.serial = nextSerial_++;

        flat_.record(wf, ui, slot.result);

        const uint32_t expectedIssued = static_cast<uint32_t>(ui.draws.size());
        const uint64_t expectedDigest = level_ui::digest(ui);
        if (slot.result.issued != expectedIssued)
        {
            failureMsg = "issued count mismatch on serial " + std::to_string(wf.serial) +
                         ": got " + std::to_string(slot.result.issued) + ", expected " +
                         std::to_string(expectedIssued);
            return false;
        }
        if (slot.result.digest != expectedDigest)
        {
            failureMsg = "digest mismatch on serial " + std::to_string(wf.serial);
            return false;
        }

        vkRequire(vkEndCommandBuffer(slot.cmd), "vkEndCommandBuffer");

        VkCommandBufferSubmitInfo cmdSubmit{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        cmdSubmit.commandBuffer = slot.cmd;

        VkSubmitInfo2 submitInfo{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        submitInfo.commandBufferInfoCount = 1;
        submitInfo.pCommandBufferInfos = &cmdSubmit;
        vkRequire(vkQueueSubmit2(ctx_.queue, 1, &submitInfo, slot.fence), "vkQueueSubmit2");

        slot.pending = true;
        slot.sampled = ui.sample;
        slot.frame = wf;
        slot.verify = std::move(verify);
        ++framesSubmitted_;
        return true;
    }

    bool drainAll(std::string& failureMsg)
    {
        std::array<uint32_t, gamevk::Ui::slotCount> order{0, 1};
        if (slots_[0].pending && slots_[1].pending && slots_[1].frame.serial < slots_[0].frame.serial)
            order = {1, 0};
        for (uint32_t idx : order)
        {
            if (!drainSlot(slots_[idx], failureMsg))
                return false;
        }
        return true;
    }

    uint32_t framesSubmitted() const { return framesSubmitted_; }
    bool guardProbesExercised() const { return guardProbesExercised_; }

private:
    bool exerciseGuardProbes(const SlotSync& slot, std::string& failureMsg)
    {
        vkwsi::Frame wrongSerialFrame = slot.frame;
        wrongSerialFrame.serial = slot.frame.serial + gamevk::Ui::slotCount;
        level_ui::Result probeResult{};

        bool rejectedWrongSerial = false;
        try
        {
            flat_.finishAfterWait(wrongSerialFrame, probeResult);
        }
        catch (const std::runtime_error& ex)
        {
            if (std::strcmp(ex.what(), "Vulkan Flat UI finishAfterWait slot/serial mismatch") != 0)
            {
                failureMsg = std::string("finishAfterWait wrong-serial threw unexpected message: ") + ex.what();
                return false;
            }
            rejectedWrongSerial = true;
        }
        if (!rejectedWrongSerial)
        {
            failureMsg = "finishAfterWait accepted wrong future serial on pending sampled slot";
            return false;
        }

        vkRequire(vkResetCommandBuffer(probeCmd_, 0), "vkResetCommandBuffer(probe)");
        VkCommandBufferBeginInfo beginInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkRequire(vkBeginCommandBuffer(probeCmd_, &beginInfo), "vkBeginCommandBuffer(probe)");

        vkwsi::Frame reuseFrame = slot.frame;
        reuseFrame.cmd = probeCmd_;
        reuseFrame.serial = slot.frame.serial + gamevk::Ui::slotCount;

        level_ui::Frame reuseUi{};
        reuseUi.deviceFrame = nextDeviceFrame_;
        reuseUi.width = kWidth;
        reuseUi.height = kHeight;
        reuseUi.menu = false;
        reuseUi.sample = false;

        bool rejectedReuse = false;
        try
        {
            flat_.record(reuseFrame, reuseUi, probeResult);
        }
        catch (const std::runtime_error& ex)
        {
            if (std::strcmp(ex.what(), "Vulkan Flat UI slot reused before pending sample was drained") != 0)
            {
                vkRequire(vkEndCommandBuffer(probeCmd_), "vkEndCommandBuffer(probe)");
                failureMsg = std::string("record reuse-before-drain threw unexpected message: ") + ex.what();
                return false;
            }
            rejectedReuse = true;
        }
        vkRequire(vkEndCommandBuffer(probeCmd_), "vkEndCommandBuffer(probe)");
        if (!rejectedReuse)
        {
            failureMsg = "record accepted slot reuse before pending sample was drained";
            return false;
        }

        guardProbesExercised_ = true;
        std::cout << "[guard] Verified finishAfterWait wrong-serial rejection and record reuse-before-drain protection on slot "
                  << slot.frame.slot << " (pending serial " << slot.frame.serial
                  << ", probe serial " << reuseFrame.serial << ")\n";
        return true;
    }

    bool drainSlot(SlotSync& slot, std::string& failureMsg)
    {
        vkRequire(vkWaitForFences(ctx_.device, 1, &slot.fence, VK_TRUE, kFenceTimeoutNs), "vkWaitForFences");
        if (!slot.pending)
            return true;

        if (runGuardProbes_ && !guardProbesExercised_ && slot.sampled)
        {
            if (!exerciseGuardProbes(slot, failureMsg))
                return false;
        }

        if (slot.sampled)
        {
            flat_.finishAfterWait(slot.frame, slot.result);
        }
        else
        {
            if (!slot.result.before.empty() || !slot.result.after.empty())
            {
                failureMsg = "non-sampled frame produced readback buffers on serial " +
                             std::to_string(slot.frame.serial);
                slot.pending = false;
                return false;
            }
        }

        bool ok = true;
        if (slot.verify)
            ok = slot.verify(slot.result, failureMsg);

        slot.pending = false;
        slot.sampled = false;
        slot.verify = nullptr;
        return ok;
    }

    vkwsi::Context& ctx_;
    gamevk::Flat& flat_;
    bool runGuardProbes_ = false;
    bool guardProbesExercised_ = false;
    VkCommandPool pool_ = VK_NULL_HANDLE;
    VkCommandBuffer probeCmd_ = VK_NULL_HANDLE;
    std::array<SlotSync, gamevk::Ui::slotCount> slots_{};
    uint64_t nextSerial_ = 0;
    uint32_t nextDeviceFrame_ = 1;
    uint32_t framesSubmitted_ = 0;
};

bool runFormatSuite(Harness& harness, VkFormat format, NegativeMode negMode, bool bresenhamLines, std::string& failureMsg)
{
    const std::string fmtName = (format == VK_FORMAT_B8G8R8A8_UNORM) ? "BGRA" : "RGBA";
    const std::array<int32_t, 4> fullClip{0, 0, static_cast<int32_t>(kWidth), static_cast<int32_t>(kHeight)};

    // 1. Empty UI, menu=false, opaque black background
    {
        level_ui::Frame ui;
        ui.menu = false;
        ui.sample = true;
        if (!harness.submit(format, kBlack, ui,
            [fmtName](const level_ui::Result& r, std::string& err) {
                return checkFullBuffer(fmtName + " empty/black before", r.before, kBlack, 0, err) &&
                       checkFullBuffer(fmtName + " empty/black after", r.after, kBlack, 0, err);
            }, failureMsg))
            return false;
    }

    // 2. Empty UI, menu=false, gray 128 background
    {
        level_ui::Frame ui;
        ui.menu = false;
        ui.sample = true;
        if (!harness.submit(format, kGray128, ui,
            [fmtName](const level_ui::Result& r, std::string& err) {
                return checkFullBuffer(fmtName + " empty/gray128 before", r.before, kGray128, 0, err) &&
                       checkFullBuffer(fmtName + " empty/gray128 after", r.after, kGray128, 0, err);
            }, failureMsg))
            return false;
    }

    // 3. Menu clear: pre-cleared to gray 128, menu=true must clear before & after to opaque black
    {
        level_ui::Frame ui;
        ui.menu = true;
        ui.sample = true;
        if (!harness.submit(format, kGray128, ui,
            [fmtName](const level_ui::Result& r, std::string& err) {
                return checkFullBuffer(fmtName + " menu-clear before", r.before, kBlack, 0, err) &&
                       checkFullBuffer(fmtName + " menu-clear after", r.after, kBlack, 0, err);
            }, failureMsg))
            return false;
    }

    // 4. Menu clear non-sampled (exercise non-sampled menu=true path)
    {
        level_ui::Frame ui;
        ui.menu = true;
        ui.sample = false;
        if (!harness.submit(format, kGray128, ui, nullptr, failureMsg))
            return false;
    }

    // 5. Opaque reticle invariant on both opaque black and gray 128 backgrounds
    for (Rgba bg : {kBlack, kGray128})
    {
        const Rgba reticleColor{0x20, 0xC0, 0x60, 255};
        level_ui::Frame ui;
        ui.menu = false;
        ui.sample = true;
        ui.draws.push_back(makeReticleLine(fullClip, 10.0f, 9.0f, 40.0f, 9.0f, reticleColor));
        if (!harness.submit(format, bg, ui,
            [fmtName, bg, reticleColor](const level_ui::Result& r, std::string& err) {
                return checkFullBuffer(fmtName + " reticle before", r.before, bg, 0, err) &&
                       checkRect(fmtName + " reticle line", r.after, 12, 9, 38, 10, reticleColor, 0, err) &&
                       checkRect(fmtName + " reticle above", r.after, 12, 7, 38, 8, bg, 0, err) &&
                       checkRect(fmtName + " reticle below", r.after, 12, 11, 38, 12, bg, 0, err);
            }, failureMsg))
            return false;
    }

    // 5b. Subpixel reticle endpoint coverage against diamond-exit rule (requires bresenhamLines)
    if (bresenhamLines)
    {
        struct SegmentCase
        {
            const char* name;
            float x0, y0, x1, y1;
        };
        const SegmentCase cases[] = {
            {"vert_stop_inside_diamond", 20.115f, 15.236f, 20.115f, 3.436f},
            {"horiz_start_and_exit", 30.025f, 9.145f, 42.825f, 9.145f},
            {"horiz_short_span_two_diamonds", 50.115f, 9.145f, 51.115f, 9.145f},
            {"vert_start_and_exit", 65.255f, 4.041f, 65.255f, 16.841f},
        };
        const Rgba reticleColor{255, 255, 255, 255};
        for (const SegmentCase& c : cases)
        {
            level_ui::Frame ui;
            ui.menu = false;
            ui.sample = true;
            ui.draws.push_back(makeReticleLine(fullClip, c.x0, c.y0, c.x1, c.y1, reticleColor));
            if (!harness.submit(format, kGray128, ui,
                [fmtName, c, reticleColor](const level_ui::Result& r, std::string& err) {
                    return checkFullBuffer(fmtName + " " + c.name + " before", r.before, kGray128, 0, err) &&
                           checkDiamondExitLine(fmtName + " " + c.name + " after", r.after,
                               c.x0, c.y0, c.x1, c.y1, reticleColor, kGray128, err);
                }, failureMsg))
                return false;
        }
    }

    // 6. Half-open scissor and zero-area scissor
    {
        const Rgba texColor{200, 100, 50, 255};
        const Rgba vertColor{255, 255, 255, 160};
        auto img = makeSolidImage(4, 4, texColor);
        const Rgba expected = blendOver(kGray128, modulateRgba(texColor, vertColor));

        level_ui::Frame ui;
        ui.menu = false;
        ui.sample = true;
        ui.draws.push_back(makeTexturedDraw(
            level_ui::Role::Artwork, false, {20, 4, 50, 14}, "ui\\scissor_quad",
            img, makeQuad(4.5f, 1.5f, 80.5f, 17.5f, vertColor)));
        if (!harness.submit(format, kGray128, ui,
            [fmtName, expected](const level_ui::Result& r, std::string& err) {
                return checkFullBuffer(fmtName + " scissor before", r.before, kGray128, 0, err) &&
                       checkRect(fmtName + " scissor inside", r.after, 21, 5, 49, 13, expected, 1, err) &&
                       checkRect(fmtName + " scissor left", r.after, 10, 5, 20, 13, kGray128, 0, err) &&
                       checkRect(fmtName + " scissor right", r.after, 50, 5, 60, 13, kGray128, 0, err) &&
                       checkRect(fmtName + " scissor top", r.after, 21, 2, 49, 4, kGray128, 0, err) &&
                       checkRect(fmtName + " scissor bottom", r.after, 21, 14, 49, 16, kGray128, 0, err);
            }, failureMsg))
            return false;

        level_ui::Frame zeroUi;
        zeroUi.menu = false;
        zeroUi.sample = true;
        zeroUi.draws.push_back(makeTexturedDraw(
            level_ui::Role::Artwork, false, {20, 4, 20, 14}, "ui\\zero_scissor",
            img, makeQuad(4.5f, 1.5f, 80.5f, 17.5f, vertColor)));
        if (!harness.submit(format, kGray128, zeroUi,
            [fmtName](const level_ui::Result& r, std::string& err) {
                return checkFullBuffer(fmtName + " zero-scissor before", r.before, kGray128, 0, err) &&
                       checkFullBuffer(fmtName + " zero-scissor after", r.after, kGray128, 0, err);
            }, failureMsg))
            return false;
    }

    // 7. Straight-alpha overlapping translucent sprites in both orders (+ CLI negatives)
    {
        const Rgba white{255, 255, 255, 255};
        auto imgA = makeSolidImage(2, 2, Rgba{220, 40, 60, 255});
        auto imgB = makeSolidImage(2, 2, Rgba{30, 100, 230, 255});
        const Rgba vertA{255, 255, 255, 128};
        const Rgba vertB{255, 255, 255, 192};

        const Rgba expectedA = blendOver(kGray128, modulateRgba(Rgba{220, 40, 60, 255}, vertA));
        const Rgba expectedB = blendOver(kGray128, modulateRgba(Rgba{30, 100, 230, 255}, vertB));
        const Rgba expectedAB = blendOver(expectedA, modulateRgba(Rgba{30, 100, 230, 255}, vertB));
        const Rgba expectedBA = blendOver(expectedB, modulateRgba(Rgba{220, 40, 60, 255}, vertA));

        Rgba submittedVertA = vertA;
        if (negMode == NegativeMode::WrongAlpha && format == VK_FORMAT_B8G8R8A8_UNORM)
            submittedVertA.a = 200;

        level_ui::Draw drawA = makeTexturedDraw(
            level_ui::Role::Artwork, false, fullClip, "ui\\overlap_a",
            imgA, makeQuad(9.5f, 2.5f, 39.5f, 14.5f, submittedVertA));
        level_ui::Draw drawB = makeTexturedDraw(
            level_ui::Role::Artwork, false, fullClip, "ui\\overlap_b",
            imgB, makeQuad(24.5f, 4.5f, 59.5f, 16.5f, vertB));

        level_ui::Frame uiAB;
        uiAB.menu = false;
        uiAB.sample = true;
        if (negMode == NegativeMode::Reorder && format == VK_FORMAT_B8G8R8A8_UNORM)
        {
            uiAB.draws.push_back(drawB);
            uiAB.draws.push_back(drawA);
        }
        else
        {
            uiAB.draws.push_back(drawA);
            uiAB.draws.push_back(drawB);
        }

        if (!harness.submit(format, kGray128, uiAB,
            [fmtName, expectedA, expectedB, expectedAB](const level_ui::Result& r, std::string& err) {
                return checkFullBuffer(fmtName + " overlap A->B before", r.before, kGray128, 0, err) &&
                       checkRect(fmtName + " overlap A-only", r.after, 12, 4, 23, 13, expectedA, 1, err) &&
                       checkRect(fmtName + " overlap B-only", r.after, 41, 6, 57, 15, expectedB, 1, err) &&
                       checkRect(fmtName + " overlap A->B", r.after, 26, 6, 38, 13, expectedAB, 2, err);
            }, failureMsg))
            return false;

        // Clean reverse order B -> A
        level_ui::Frame uiBA;
        uiBA.menu = false;
        uiBA.sample = true;
        uiBA.draws.push_back(makeTexturedDraw(
            level_ui::Role::Artwork, false, fullClip, "ui\\overlap_b",
            imgB, makeQuad(24.5f, 4.5f, 59.5f, 16.5f, vertB)));
        uiBA.draws.push_back(makeTexturedDraw(
            level_ui::Role::Artwork, false, fullClip, "ui\\overlap_a",
            imgA, makeQuad(9.5f, 2.5f, 39.5f, 14.5f, vertA)));

        if (!harness.submit(format, kGray128, uiBA,
            [fmtName, expectedBA](const level_ui::Result& r, std::string& err) {
                return checkFullBuffer(fmtName + " overlap B->A before", r.before, kGray128, 0, err) &&
                       checkRect(fmtName + " overlap B->A", r.after, 26, 6, 38, 13, expectedBA, 2, err);
            }, failureMsg))
            return false;
        (void)white;
    }

    // 8. Glyph (coverage independent of RGB), TintedGlyph (samples RGB), Inverse, and topology switching
    {
        const Rgba fontTex{25, 230, 40, 180};
        const Rgba fontVert{240, 60, 120, 200};
        auto fontImg = makeSolidImage(4, 4, fontTex);

        const Rgba invTex{210, 90, 45, 64};
        const Rgba invVert{16, 32, 48, 64}; // must be ignored by Inverse
        auto invImg = makeSolidImage(4, 4, invTex);

        const Rgba reticleCol{250, 240, 30, 255};

        const Rgba expectedGlyph = blendOver(kGray128, glyphRgba(fontTex, fontVert));
        const Rgba expectedTinted = blendOver(kGray128, modulateRgba(fontTex, fontVert));
        const Rgba expectedInverse = blendOver(kGray128, inverseRgba(invTex));

        level_ui::Frame ui;
        ui.menu = false;
        ui.sample = true;
        // Triangle list (Glyph)
        ui.draws.push_back(makeTexturedDraw(
            level_ui::Role::Glyph, false, fullClip, "ui\\font_glyph",
            fontImg, makeQuad(3.5f, 2.5f, 19.5f, 14.5f, fontVert)));
        // Line list (Reticle) -> switch to LINE_LIST
        ui.draws.push_back(makeReticleLine(fullClip, 22.0f, 9.0f, 34.0f, 9.0f, reticleCol));
        // Triangle list (TintedGlyph) -> switch back to TRIANGLE_LIST
        ui.draws.push_back(makeTexturedDraw(
            level_ui::Role::TintedGlyph, true, fullClip, "ui\\font_tinted",
            fontImg, makeQuad(36.5f, 2.5f, 52.5f, 14.5f, fontVert)));
        // Triangle list (Inverse)
        ui.draws.push_back(makeTexturedDraw(
            level_ui::Role::Inverse, false, fullClip, "ui\\font_inverse",
            invImg, makeQuad(56.5f, 2.5f, 72.5f, 14.5f, invVert)));
        // Line list (Reticle) -> switch to LINE_LIST again
        ui.draws.push_back(makeReticleLine(fullClip, 76.0f, 9.0f, 90.0f, 9.0f, reticleCol));

        if (!harness.submit(format, kGray128, ui,
            [fmtName, expectedGlyph, expectedTinted, expectedInverse, reticleCol](const level_ui::Result& r, std::string& err) {
                return checkFullBuffer(fmtName + " roles+topo before", r.before, kGray128, 0, err) &&
                       checkRect(fmtName + " role Glyph", r.after, 5, 4, 18, 13, expectedGlyph, 1, err) &&
                       checkRect(fmtName + " topo Reticle1", r.after, 24, 9, 32, 10, reticleCol, 0, err) &&
                       checkRect(fmtName + " role TintedGlyph", r.after, 38, 4, 51, 13, expectedTinted, 1, err) &&
                       checkRect(fmtName + " role Inverse", r.after, 58, 4, 71, 13, expectedInverse, 1, err) &&
                       checkRect(fmtName + " topo Reticle2", r.after, 78, 9, 88, 10, reticleCol, 0, err);
            }, failureMsg))
            return false;
    }

    // 9. Movie (Role::Movie = 5): raw V U Y A decoding across 18 versions per format (9 per slot).
    for (int i = 0; i < 18; ++i)
    {
        const uint8_t vByte = static_cast<uint8_t>(40 + i * 10);
        const uint8_t uByte = static_cast<uint8_t>(210 - i * 8);
        const uint8_t yByte = static_cast<uint8_t>(60 + i * 9);
        const uint8_t aByte = static_cast<uint8_t>(15 + i * 12);
        const uint8_t vertAlpha = (i % 2 == 0) ? 255 : 192;

        auto movieImg = makeSolidImage(4, 4, Rgba{vByte, uByte, yByte, aByte});
        const Rgba decoded = movieToRgba(vByte, uByte, yByte, vertAlpha);
        const Rgba expected = blendOver(kGray128, decoded);

        level_ui::Frame ui;
        ui.menu = false;
        ui.sample = true;
        ui.draws.push_back(makeTexturedDraw(
            level_ui::Role::Movie, false, fullClip, "ui\\movie_frame",
            movieImg, makeQuad(15.5f, 3.5f, 45.5f, 15.5f, Rgba{33, 66, 99, vertAlpha})));

        if (!harness.submit(format, kGray128, ui,
            [fmtName, i, expected](const level_ui::Result& r, std::string& err) {
                return checkFullBuffer(fmtName + " movie#" + std::to_string(i) + " before", r.before, kGray128, 0, err) &&
                       checkRect(fmtName + " movie#" + std::to_string(i) + " after", r.after, 17, 5, 44, 14, expected, 2, err) &&
                       checkRect(fmtName + " movie#" + std::to_string(i) + " outside", r.after, 2, 5, 13, 14, kGray128, 0, err);
            }, failureMsg))
            return false;
    }

    return true;
}

} // namespace

int main(int argc, char** argv)
{
    NegativeMode negMode = NegativeMode::None;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--wrong-alpha")
        {
            if (negMode != NegativeMode::None)
            {
                std::cerr << "Error: --wrong-alpha and --reorder are mutually exclusive\n";
                return 2;
            }
            negMode = NegativeMode::WrongAlpha;
        }
        else if (arg == "--reorder")
        {
            if (negMode != NegativeMode::None)
            {
                std::cerr << "Error: --wrong-alpha and --reorder are mutually exclusive\n";
                return 2;
            }
            negMode = NegativeMode::Reorder;
        }
        else
        {
            std::cerr << "Unknown argument: " << arg << "\n";
            return 2;
        }
    }

    vkwsi::Context ctx;
    vkwsi::Context::Options opts;
    opts.validation = true;
    opts.gpu = -1;
    opts.bresenhamLines = true;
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
    if (!ctx.bresenhamLines)
    {
        std::cout << "[flat] fallback: VK_EXT_line_rasterization/bresenhamLines unavailable; "
                     "skipping diamond-exit endpoint coverage parity checks\n";
    }

    int exitCode = 0;
    std::string failureMsg;
    uint32_t totalFrames = 0;

    try
    {
        gamevk::Flat flat(ctx.physical, ctx.device, logCallback, ctx.bresenhamLines);
        Harness harness(ctx, flat, negMode == NegativeMode::None);

        if (!runFormatSuite(harness, VK_FORMAT_B8G8R8A8_UNORM, negMode, ctx.bresenhamLines, failureMsg) ||
            !runFormatSuite(harness, VK_FORMAT_R8G8B8A8_UNORM, negMode, ctx.bresenhamLines, failureMsg) ||
            !harness.drainAll(failureMsg))
        {
            exitCode = 1;
        }
        else if (negMode == NegativeMode::None && !harness.guardProbesExercised())
        {
            failureMsg = "Guard probes were not exercised during normal run";
            exitCode = 1;
        }
        totalFrames = harness.framesSubmitted();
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
    std::cout << "Frames submitted: " << totalFrames
              << ", validationErrors=" << valErrors
              << ", validationWarnings=" << valWarnings << "\n";

    if (valErrors != 0 || valWarnings != 0)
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

    if (totalFrames < 36)
    {
        std::cerr << "FAIL: expected at least 36 frames, got " << totalFrames << "\n";
        return 1;
    }

    std::cout << "PASS: all flat UI composition checks succeeded (" << totalFrames << " frames, guard probes exercised)\n";
    return 0;
}
