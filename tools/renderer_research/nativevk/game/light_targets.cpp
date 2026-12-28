// light_targets.cpp — N7 M1 A deferred-lighting attachments implementation.
//
// Author: GLM 5.3 Flash (Z.AI, T3 Code), 14 December 2026.
// AI-Model: GLM 5.3 Flash (glm-5.3-flash, z.ai).
// N71Targets2 revision: ShaderRead tracked state, caller-facing toSampled /
// toAttachment transitions (colour->colour WAW included), robust begin/stage
// layouts, serial-ordering and fail-closed snapshot guards - same model.
// N71Targets3 revision by Claude Sonnet 5.5 (claude-sonnet-5-5, Anthropic,
// Claude Code in T3 Code), 14 December 2026: every plane now carries the
// device it was created on (PlaneRes::device was never assigned, so the first
// vkCreateImage ran on VK_NULL_HANDLE), null device/physical handles are
// rejected before any Vulkan query, plane creation and resize roll back
// completely on failure, device image limits are validated before anything is
// destroyed, and toSampled/toAttachment/snapshot/stageCopies require
// beginFrame() in the current epoch (same-size reuse keeps the planes in a
// valid tracked layout, so the layout check alone cannot catch a missing
// beginFrame there).
//
// Vulkan 1.3 core only (synchronization2 barriers, dynamic rendering stays
// caller-owned). CPU-recorded work: the class records barriers and whole-image
// copies on the caller's command buffer and reads mapped memory in drain()
// after the caller's fence wait. It never submits, never waits and never owns
// queue objects.

#include "light_targets.h"

#include "buffers.h"

#include <cstring>
#include <stdexcept>
#include <utility>
// Last on purpose: it includes windows.h, whose macros must not reach the headers above.
#include "../../../../ogsr_engine/Include/vk_frame_log.h"

namespace gamevk
{
namespace
{
constexpr VkFormat kAlbedoFormat = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkFormat kFloatFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkImageSubresourceRange kColorRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
constexpr VkImageSubresourceLayers kColorLayers{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
constexpr VkImageUsageFlags kPlaneUsage = VK_IMAGE_USAGE_SAMPLED_BIT |
    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
    VK_IMAGE_USAGE_TRANSFER_DST_BIT;

// Plane formats in DX12 contract order (albedo, position, accum, scene).
constexpr VkFormat kPlaneFormats[LightTargets::planeCount] = {
    kAlbedoFormat, kFloatFormat, kFloatFormat, kFloatFormat};

// Tight readback byte size per pixel in Raw order: position, albedo, accum,
// scene, sky, weather. Albedo is RGBA8; every other plane is RGBA16F.
constexpr uint32_t kRawBytesPerPixel[LightTargets::rawCount] = {8, 4, 8, 8, 8, 8};

// Raw readback index of each owned plane (DX12 contract plane order).
constexpr uint32_t kPlaneRawIndex[LightTargets::planeCount] = {
    static_cast<uint32_t>(LightTargets::Raw::Albedo),
    static_cast<uint32_t>(LightTargets::Raw::Position),
    static_cast<uint32_t>(LightTargets::Raw::Accum),
    static_cast<uint32_t>(LightTargets::Raw::Scene),
};

[[noreturn]] void fail(const char* message)
{
    throw std::runtime_error(message);
}

void check(bool ok, const char* message)
{
    if (!ok)
        fail(message);
}

uint32_t planeIndex(LightTargets::Plane plane)
{
    const uint32_t index = static_cast<uint32_t>(plane);
    check(index < LightTargets::planeCount, "Vulkan LightTargets invalid plane");
    return index;
}

uint32_t snapshotRawIndex(LightTargets::Snapshot which)
{
    check(static_cast<uint32_t>(which) < 2, "Vulkan LightTargets invalid snapshot");
    return which == LightTargets::Snapshot::Sky
        ? static_cast<uint32_t>(LightTargets::Raw::Sky)
        : static_cast<uint32_t>(LightTargets::Raw::Weather);
}
} // namespace

struct LightTargets::State
{
    // Tracked layout of each plane. snapshot() and stageCopies() always
    // restore the colour attachment layout, and toSampled()/toAttachment()
    // move planes between Attachment and ShaderRead outside rendering scopes,
    // so a recording starts from Uninitialized (fresh planes), Attachment
    // (reused planes), or ShaderRead (planes the caller left sampled).
    enum class Tracked { Uninitialized, Attachment, ShaderRead, TransferSrc, TransferDst };

    struct PlaneRes
    {
        // Device every handle below belongs to. Assigned by bind() when the
        // owning State is built and by create(); destroy() deliberately keeps
        // it so a later destroy (resize, reset, destruction) always has it.
        VkDevice device = VK_NULL_HANDLE;
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkFormat format = VK_FORMAT_UNDEFINED;
        Tracked tracked = Tracked::Uninitialized;

        void bind(VkDevice owner) noexcept
        {
            device = owner;
        }

        bool complete() const noexcept
        {
            return image != VK_NULL_HANDLE && memory != VK_NULL_HANDLE && view != VK_NULL_HANDLE;
        }

        void destroy() noexcept
        {
            // Handles only ever exist after a successful bind, so a null
            // device means there is nothing to hand back to Vulkan.
            if (device != VK_NULL_HANDLE)
            {
                if (view)
                    vkDestroyImageView(device, view, nullptr);
                if (image)
                    vkDestroyImage(device, image, nullptr);
                if (memory)
                    vkFreeMemory(device, memory, nullptr);
            }
            view = VK_NULL_HANDLE;
            image = VK_NULL_HANDLE;
            memory = VK_NULL_HANDLE;
            format = VK_FORMAT_UNDEFINED;
            tracked = Tracked::Uninitialized;
        }

        // Creates image, memory and view. Output handles are only stored once
        // their call succeeded (a failed Vulkan call leaves its output
        // undefined), and any failure releases everything created so far
        // before rethrowing, so a throwing create() leaves the plane empty.
        void create(VkDevice owner, const VkPhysicalDeviceMemoryProperties& properties,
            VkExtent2D extent, VkFormat planeFormat)
        {
            check(owner != VK_NULL_HANDLE, "Vulkan LightTargets plane create without a device");
            check(!image && !memory && !view, "Vulkan LightTargets plane already created");
            bind(owner);
            try
            {
                VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
                ci.imageType = VK_IMAGE_TYPE_2D;
                ci.format = planeFormat;
                ci.extent = {extent.width, extent.height, 1};
                ci.mipLevels = 1;
                ci.arrayLayers = 1;
                ci.samples = VK_SAMPLE_COUNT_1_BIT;
                ci.tiling = VK_IMAGE_TILING_OPTIMAL;
                // Sampled, colour attachment and both transfer directions; the
                // planes are independent of the SDR display and never carry
                // swapchain usage.
                ci.usage = kPlaneUsage;
                ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
                VkImage newImage = VK_NULL_HANDLE;
                require(vkCreateImage(device, &ci, nullptr, &newImage), "create light target plane");
                image = newImage;

                VkMemoryRequirements requirements{};
                vkGetImageMemoryRequirements(device, image, &requirements);
                VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
                allocation.allocationSize = requirements.size;
                allocation.memoryTypeIndex = memoryType(properties, requirements.memoryTypeBits,
                    VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
                VkDeviceMemory newMemory = VK_NULL_HANDLE;
                require(vkAllocateMemory(device, &allocation, nullptr, &newMemory),
                    "allocate light target plane");
                memory = newMemory;
                require(vkBindImageMemory(device, image, memory, 0), "bind light target plane");

                VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
                vi.image = image;
                vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
                vi.format = planeFormat;
                vi.subresourceRange = kColorRange;
                VkImageView newView = VK_NULL_HANDLE;
                require(vkCreateImageView(device, &vi, nullptr, &newView), "create light target view");
                view = newView;
            }
            catch (...)
            {
                destroy();
                throw;
            }
            format = planeFormat;
            tracked = Tracked::Uninitialized;
        }

        void barrier(VkCommandBuffer cmd, Tracked to,
            VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
            VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess)
        {
            VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            b.srcStageMask = srcStage;
            b.srcAccessMask = srcAccess;
            b.dstStageMask = dstStage;
            b.dstAccessMask = dstAccess;
            b.oldLayout = tracked == Tracked::Uninitialized ? VK_IMAGE_LAYOUT_UNDEFINED
                          : tracked == Tracked::Attachment  ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                          : tracked == Tracked::ShaderRead  ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                          : tracked == Tracked::TransferDst ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL
                                                            : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            b.newLayout = to == Tracked::Attachment   ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL
                          : to == Tracked::ShaderRead  ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                          : to == Tracked::TransferSrc ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL
                                                       : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.image = image;
            b.subresourceRange = kColorRange;
            VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            dependency.imageMemoryBarrierCount = 1;
            dependency.pImageMemoryBarriers = &b;
            vkCmdPipelineBarrier2(cmd, &dependency);
            tracked = to;
        }
    };

    // One growable mapped buffer per raw plane, in Raw order.
    struct Readbacks
    {
        explicit Readbacks(VkDevice device)
            : position(device), albedo(device), accum(device), scene(device), sky(device), weather(device) {}
        MappedBuffer position;
        MappedBuffer albedo;
        MappedBuffer accum;
        MappedBuffer scene;
        MappedBuffer sky;
        MappedBuffer weather;

        MappedBuffer& raw(uint32_t index)
        {
            switch (index)
            {
            case 0: return position;
            case 1: return albedo;
            case 2: return accum;
            case 3: return scene;
            case 4: return sky;
            case 5: return weather;
            default: fail("Vulkan LightTargets invalid raw index");
            }
        }
    };

    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties memoryProperties{};
    vk_game::Log log = nullptr;
    std::array<PlaneRes, planeCount> planes{};
    PlaneRes behind; // sky and clouds behind the resolve; never read back
    Readbacks readbacks;
    uint32_t boundSlot = LightTargets::kUnboundSlot;
    uint32_t width = 0;
    uint32_t height = 0;
    uint64_t epochSerial = 0;
    bool sampled = false;
    bool pending = false;
    bool skyTaken = false;
    bool weatherTaken = false;
    bool frameBegun = false;
    // True only between a fully successful prepare() and the next prepare(),
    // reset() or failure. A prepare() that throws after it started mutating
    // leaves the instance unready, never half bound.
    bool ready = false;

    State(VkDevice dev, VkPhysicalDevice phys, vk_game::Log callback)
        : physical(phys), device(dev), log(callback), readbacks(dev)
    {
        // Null handles are rejected before any Vulkan call is made with them.
        check(dev != VK_NULL_HANDLE, "Vulkan LightTargets requires a valid device");
        check(phys != VK_NULL_HANDLE, "Vulkan LightTargets requires a valid physical device");
        vkGetPhysicalDeviceMemoryProperties(physical, &memoryProperties);
        // Every plane owns its device from the start, so destroy() is correct
        // for any plane in any lifecycle state (fresh, resized, reset).
        for (auto& plane : planes)
            plane.bind(device);
        behind.bind(device);
    }

    ~State()
    {
        // Caller contract: the device is idle for this instance when the last
        // reference dies (same retirement discipline as the world targets).
        for (auto& plane : planes)
            plane.destroy();
        behind.destroy();
    }

    bool planesComplete() const
    {
        for (const auto& plane : planes)
        {
            if (!plane.complete())
                return false;
        }
        return true;
    }

    bool bound() const
    {
        return ready && boundSlot != LightTargets::kUnboundSlot && planesComplete();
    }

    uint64_t rawBytes(uint32_t rawIndex) const
    {
        return static_cast<uint64_t>(width) * height * kRawBytesPerPixel[rawIndex];
    }

    void destroyPlanes() noexcept
    {
        for (auto& plane : planes)
            plane.destroy();
        behind.destroy();
    }

    // Pure queries, no mutation: a device that cannot hold the planes rejects
    // the prepare() before anything is destroyed.
    void validatePlaneSupport(uint32_t newWidth, uint32_t newHeight) const
    {
        constexpr VkFormatFeatureFlags required = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
            VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT |
            VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
        for (VkFormat planeFormat : {kAlbedoFormat, kFloatFormat})
        {
            VkFormatProperties props{};
            vkGetPhysicalDeviceFormatProperties(physical, planeFormat, &props);
            check((props.optimalTilingFeatures & required) == required,
                "Vulkan LightTargets format lacks required features");
            VkImageFormatProperties limits{};
            const VkResult result = vkGetPhysicalDeviceImageFormatProperties(physical, planeFormat,
                VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, kPlaneUsage, 0, &limits);
            check(result != VK_ERROR_FORMAT_NOT_SUPPORTED,
                "Vulkan LightTargets format lacks required features");
            require(result, "query light target image limits");
            check(newWidth <= limits.maxExtent.width && newHeight <= limits.maxExtent.height &&
                    (limits.sampleCounts & VK_SAMPLE_COUNT_1_BIT) != 0,
                "Vulkan LightTargets extent exceeds device image limits");
        }
    }

    // All-or-nothing: a throw from any plane releases the planes created
    // before it and leaves the extent unset, so no partial set survives.
    void createPlanes(uint32_t newWidth, uint32_t newHeight)
    {
        const VkExtent2D extent{newWidth, newHeight};
        try
        {
            for (uint32_t i = 0; i < planeCount; ++i)
                planes[i].create(device, memoryProperties, extent, kPlaneFormats[i]);
            behind.create(device, memoryProperties, extent, kFloatFormat);
        }
        catch (...)
        {
            destroyPlanes();
            width = 0;
            height = 0;
            throw;
        }
    }

    void ensureReadbacks()
    {
        for (uint32_t i = 0; i < LightTargets::rawCount; ++i)
            readbacks.raw(i).ensure(memoryProperties,
                static_cast<VkDeviceSize>(rawBytes(i)), VK_BUFFER_USAGE_TRANSFER_DST_BIT, true);
    }

    bool readbackReady(uint32_t rawIndex)
    {
        const MappedBuffer& readback = readbacks.raw(rawIndex);
        return readback.mapped != nullptr && readback.buffer != VK_NULL_HANDLE &&
            readback.capacity >= static_cast<VkDeviceSize>(rawBytes(rawIndex));
    }

    static void copyToReadback(VkCommandBuffer cmd, VkImage image, VkBuffer buffer,
        uint32_t extentWidth, uint32_t extentHeight)
    {
        VkBufferImageCopy copy{};
        copy.bufferRowLength = 0; // tightly packed rows, no padding
        copy.bufferImageHeight = 0;
        copy.imageSubresource = kColorLayers;
        copy.imageExtent = {extentWidth, extentHeight, 1};
        vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &copy);
    }

    void prepare(const vkwsi::Frame& frame, uint32_t newWidth, uint32_t newHeight, bool sampledEpoch)
    {
        // Fail-closed validation before any mutation: an invalid reuse never
        // destroys a pending sample.
        check(frame.slot != LightTargets::kUnboundSlot, "Vulkan LightTargets invalid frame slot");
        check(boundSlot == LightTargets::kUnboundSlot || frame.slot == boundSlot,
            "Vulkan LightTargets slot mismatch");
        check(newWidth != 0 && newHeight != 0 && newWidth <= LightTargets::maxDimension &&
                newHeight <= LightTargets::maxDimension &&
                static_cast<uint64_t>(newWidth) * newHeight <= LightTargets::maxPixels,
            "Vulkan LightTargets invalid extent");
        check(frame.extent.width == newWidth && frame.extent.height == newHeight,
            "Vulkan LightTargets extent mismatch with frame");
        check(!pending, "Vulkan LightTargets slot reused before pending sample was drained");
        check(boundSlot == LightTargets::kUnboundSlot || frame.serial > epochSerial,
            "Vulkan LightTargets serial already consumed by this slot");
        const bool rebuild = !planesComplete() || width != newWidth || height != newHeight;
        if (rebuild)
            validatePlaneSupport(newWidth, newHeight);

        // Mutation starts here. Anything below that throws leaves the instance
        // unready (every recording entry point rejects with its "before
        // prepare" message) and either all four planes or none; the slot
        // binding and serial are only committed once everything succeeded, so
        // the caller can retry the same slot with a newer serial or reset().
        ready = false;
        skyTaken = false;
        weatherTaken = false;
        pending = false;
        sampled = false;
        frameBegun = false;
        if (rebuild)
        {
            // Resize (or first use): release and rebuild the planes. Runs only
            // at retired reuse, so no fence is outstanding for this instance.
            // Readbacks are retained: only their capacity matters and it only
            // ever grows.
            destroyPlanes();
            width = 0;
            height = 0;
            createPlanes(newWidth, newHeight);
            width = newWidth;
            height = newHeight;
        }
        if (sampledEpoch)
            ensureReadbacks();
        boundSlot = frame.slot;
        epochSerial = frame.serial;
        sampled = sampledEpoch;
        ready = true;
        if (log && vk_frame_log::on())
            log("R5VK light targets prepared slot=%u serial=%llu extent=%ux%u sampled=%u",
                boundSlot, static_cast<unsigned long long>(epochSerial), width, height,
                sampledEpoch ? 1u : 0u);
    }

    void beginFrame(VkCommandBuffer cmd)
    {
        check(cmd != VK_NULL_HANDLE, "Vulkan LightTargets beginFrame without a command buffer");
        check(bound(), "Vulkan LightTargets beginFrame before prepare");
        check(!frameBegun, "Vulkan LightTargets beginFrame already recorded for this epoch");
        // Validate every plane first so a rejection never records a partial
        // set of barriers.
        for (const auto& plane : planes)
        {
            check(plane.tracked == Tracked::Uninitialized || plane.tracked == Tracked::Attachment ||
                    plane.tracked == Tracked::ShaderRead,
                "Vulkan LightTargets beginFrame in unexpected tracked layout");
        }
        for (auto& plane : planes)
        {
            switch (plane.tracked)
            {
            case Tracked::Uninitialized:
                // Fresh planes: discard whatever a previous lifecycle left in
                // the memory and open the colour attachment layout.
                plane.barrier(cmd, Tracked::Attachment,
                    VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
                break;
            case Tracked::ShaderRead:
                // Plane left sampled by the previous epoch (e.g. display
                // sampling of the scene plane): fragment-shader reads must
                // finish before the first colour write of this epoch.
                plane.barrier(cmd, Tracked::Attachment,
                    VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
                break;
            case Tracked::Attachment:
                // Reused planes: explicit ordering point for the retired slot,
                // the same in-frame barrier the flat UI harness records for
                // reused offscreen targets (the caller's fence wait supplies
                // the cross-submission dependency).
                plane.barrier(cmd, Tracked::Attachment,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
                break;
            default:
                fail("Vulkan LightTargets beginFrame in unexpected tracked layout");
            }
        }
        frameBegun = true;
    }

    // Tracked per-plane transitions for caller use outside rendering scopes.
    void toSampled(VkCommandBuffer cmd, LightTargets::Plane plane)
    {
        check(cmd != VK_NULL_HANDLE, "Vulkan LightTargets toSampled without a command buffer");
        check(bound(), "Vulkan LightTargets toSampled before prepare");
        PlaneRes& res = planes[planeIndex(plane)];
        check(res.tracked == Tracked::Attachment,
            "Vulkan LightTargets toSampled in unexpected tracked layout");
        // Same-size reuse leaves the planes in a valid tracked layout, so the
        // layout check above cannot see a missing beginFrame(): require it.
        check(frameBegun, "Vulkan LightTargets toSampled before beginFrame");
        res.barrier(cmd, Tracked::ShaderRead,
            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
            VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);
    }

    void toAttachment(VkCommandBuffer cmd, LightTargets::Plane plane)
    {
        check(cmd != VK_NULL_HANDLE, "Vulkan LightTargets toAttachment without a command buffer");
        check(bound(), "Vulkan LightTargets toAttachment before prepare");
        PlaneRes& res = planes[planeIndex(plane)];
        check(res.tracked == Tracked::ShaderRead || res.tracked == Tracked::Attachment,
            "Vulkan LightTargets toAttachment in unexpected tracked layout");
        // A reused plane left sampled or attached passes the layout check
        // above; only the per-epoch beginFrame() flag tells it was not begun.
        check(frameBegun, "Vulkan LightTargets toAttachment before beginFrame");
        if (res.tracked == Tracked::ShaderRead)
        {
            res.barrier(cmd, Tracked::Attachment,
                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        }
        else
        {
            // Colour -> colour WAW / load ordering: dynamic rendering gives
            // no implicit ordering between two rendering scopes writing the
            // same attachment (duplicate clears or a load after a store).
            res.barrier(cmd, Tracked::Attachment,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        }
    }

    void copyIntoAccum(VkCommandBuffer cmd, VkImage source)
    {
        check(cmd != VK_NULL_HANDLE && source != VK_NULL_HANDLE,
            "Vulkan LightTargets copyIntoAccum without a command buffer or source");
        check(bound() && frameBegun, "Vulkan LightTargets copyIntoAccum before beginFrame");
        PlaneRes& accum = planes[planeIndex(LightTargets::Plane::Accum)];
        check(accum.tracked == Tracked::Attachment || accum.tracked == Tracked::ShaderRead,
            "Vulkan LightTargets copyIntoAccum in unexpected tracked layout");
        accum.barrier(cmd, Tracked::TransferDst, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
            VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        VkImageCopy region{};
        region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.extent = {width, height, 1};
        vkCmdCopyImage(cmd, source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, accum.image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        accum.barrier(cmd, Tracked::ShaderRead, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);
    }

    VkImageView copySceneBehind(VkCommandBuffer cmd)
    {
        check(cmd != VK_NULL_HANDLE, "Vulkan LightTargets copySceneBehind without a command buffer");
        check(bound() && frameBegun, "Vulkan LightTargets copySceneBehind before beginFrame");
        PlaneRes& scene = planes[planeIndex(LightTargets::Plane::Scene)];
        check(scene.tracked == Tracked::Attachment,
            "Vulkan LightTargets copySceneBehind in unexpected tracked layout");
        scene.barrier(cmd, Tracked::TransferSrc, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        behind.barrier(cmd, Tracked::TransferDst, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
            VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        VkImageCopy region{};
        region.srcSubresource = region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.extent = {width, height, 1};
        vkCmdCopyImage(cmd, scene.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, behind.image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        behind.barrier(cmd, Tracked::ShaderRead, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);
        scene.barrier(cmd, Tracked::Attachment, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_NONE,
            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        return behind.view;
    }

    void snapshot(VkCommandBuffer cmd, LightTargets::Snapshot which)
    {
        // Argument validity first: an unknown enum must never mutate state.
        const uint32_t rawIndex = snapshotRawIndex(which);
        check(cmd != VK_NULL_HANDLE, "Vulkan LightTargets snapshot without a command buffer");
        check(bound(), "Vulkan LightTargets snapshot before prepare");
        check(sampled, "Vulkan LightTargets snapshot on non-sampled frame");
        PlaneRes& accum = planes[planeIndex(LightTargets::Plane::Accum)];
        check(accum.tracked == Tracked::Attachment || accum.tracked == Tracked::ShaderRead,
            "Vulkan LightTargets snapshot in unexpected tracked layout");
        check(frameBegun, "Vulkan LightTargets snapshot before beginFrame");
        check(readbackReady(rawIndex), "Vulkan LightTargets readback is missing");
        if (which == LightTargets::Snapshot::Sky)
        {
            check(!skyTaken && !weatherTaken, "Vulkan LightTargets snapshot already recorded");
            skyTaken = true;
        }
        else
        {
            check(skyTaken && !weatherTaken,
                "Vulkan LightTargets snapshots must be recorded sky then weather");
            weatherTaken = true;
        }
        if (accum.tracked == Tracked::ShaderRead)
        {
            accum.barrier(cmd, Tracked::TransferSrc,
                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        }
        else
        {
            accum.barrier(cmd, Tracked::TransferSrc,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        }
        copyToReadback(cmd, accum.image, readbacks.raw(rawIndex).buffer, width, height);
        accum.barrier(cmd, Tracked::Attachment,
            VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_NONE,
            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    }

    void stageCopies(const vkwsi::Frame& frame, VkCommandBuffer cmd)
    {
        check(cmd != VK_NULL_HANDLE, "Vulkan LightTargets stage without a command buffer");
        check(bound(), "Vulkan LightTargets stage before prepare");
        check(sampled, "Vulkan LightTargets stage on non-sampled frame");
        check(!pending, "Vulkan LightTargets capture already staged");
        check(frame.slot == boundSlot && frame.serial == epochSerial,
            "Vulkan LightTargets stage frame is not the bound epoch");
        check(frameBegun, "Vulkan LightTargets stage before beginFrame");
        check(skyTaken && weatherTaken,
            "Vulkan LightTargets stage requires both sky and weather snapshots");
        for (auto& plane : planes)
        {
            check(plane.tracked == Tracked::Attachment || plane.tracked == Tracked::ShaderRead,
                "Vulkan LightTargets stage in unexpected tracked layout");
        }
        for (uint32_t i = 0; i < LightTargets::rawCount; ++i)
            check(readbackReady(i), "Vulkan LightTargets readback is missing");
        for (uint32_t i = 0; i < planeCount; ++i)
        {
            PlaneRes& plane = planes[i];
            if (plane.tracked == Tracked::ShaderRead)
            {
                plane.barrier(cmd, Tracked::TransferSrc,
                    VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT,
                    VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
            }
            else
            {
                plane.barrier(cmd, Tracked::TransferSrc,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
            }
            copyToReadback(cmd, plane.image, readbacks.raw(kPlaneRawIndex[i]).buffer, width, height);
            plane.barrier(cmd, Tracked::Attachment,
                VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_NONE,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        }
        // Every copy above becomes visible to the host together, after the
        // caller's fence wait.
        VkMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
        barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        barrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
        barrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.memoryBarrierCount = 1;
        dependency.pMemoryBarriers = &barrier;
        vkCmdPipelineBarrier2(cmd, &dependency);
        pending = true;
        if (log)
            log("R5VK light targets staged slot=%u serial=%llu extent=%ux%u",
                boundSlot, static_cast<unsigned long long>(epochSerial), width, height);
    }

    void drain(const vkwsi::Frame& frame, std::array<std::vector<uint8_t>, LightTargets::rawCount>& out)
    {
        check(bound(), "Vulkan LightTargets drain before prepare");
        check(frame.slot == boundSlot && frame.serial == epochSerial,
            "Vulkan LightTargets stale drain");
        check(pending, "Vulkan LightTargets drain before staged capture");
        // Fill a local set first: an exception (allocation, invalidate) leaves
        // the caller's output and the pending capture untouched, and the
        // caller may retry the same drain.
        std::array<std::vector<uint8_t>, LightTargets::rawCount> staged;
        for (uint32_t i = 0; i < LightTargets::rawCount; ++i)
        {
            check(readbackReady(i), "Vulkan LightTargets readback is missing");
            MappedBuffer& readback = readbacks.raw(i);
            const uint64_t bytes = rawBytes(i);
            readback.invalidate();
            staged[i].resize(static_cast<size_t>(bytes));
            std::memcpy(staged[i].data(), readback.mapped, static_cast<size_t>(bytes));
        }
        out = std::move(staged);
        pending = false;
        if (log)
            log("R5VK light targets drained slot=%u serial=%llu extent=%ux%u",
                boundSlot, static_cast<unsigned long long>(epochSerial), width, height);
    }

    void reset()
    {
        check(!pending, "Vulkan LightTargets reset while a capture is pending");
        destroyPlanes();
        for (uint32_t i = 0; i < LightTargets::rawCount; ++i)
            readbacks.raw(i).clear();
        ready = false;
        boundSlot = LightTargets::kUnboundSlot;
        width = 0;
        height = 0;
        epochSerial = 0;
        sampled = false;
        pending = false;
        skyTaken = false;
        weatherTaken = false;
        frameBegun = false;
    }
};

LightTargets::LightTargets(VkPhysicalDevice physical, VkDevice device, vk_game::Log log)
    : state_(std::make_unique<State>(device, physical, log))
{
}

LightTargets::~LightTargets() = default;

void LightTargets::prepare(const vkwsi::Frame& frame, uint32_t width, uint32_t height, bool sampled)
{
    state_->prepare(frame, width, height, sampled);
}

bool LightTargets::matches(uint32_t width, uint32_t height) const
{
    const State& s = *state_;
    return s.bound() && s.width == width && s.height == height;
}

uint32_t LightTargets::width() const
{
    return state_->width;
}

uint32_t LightTargets::height() const
{
    return state_->height;
}

uint32_t LightTargets::slot() const
{
    return state_->boundSlot;
}

uint64_t LightTargets::serial() const
{
    return state_->epochSerial;
}

bool LightTargets::sampled() const
{
    return state_->sampled;
}

bool LightTargets::pending() const
{
    return state_->pending;
}

VkImageView LightTargets::view(Plane plane) const
{
    const State& s = *state_;
    const uint32_t index = planeIndex(plane);
    check(s.bound(), "Vulkan LightTargets view before prepare");
    check(s.planes[index].view != VK_NULL_HANDLE, "Vulkan LightTargets view is missing");
    return s.planes[index].view;
}

VkImage LightTargets::image(Plane plane) const
{
    const State& s = *state_;
    const uint32_t index = planeIndex(plane);
    check(s.bound(), "Vulkan LightTargets image before prepare");
    check(s.planes[index].image != VK_NULL_HANDLE, "Vulkan LightTargets image is missing");
    return s.planes[index].image;
}

void LightTargets::beginFrame(VkCommandBuffer cmd)
{
    state_->beginFrame(cmd);
}

void LightTargets::toSampled(VkCommandBuffer cmd, Plane plane)
{
    state_->toSampled(cmd, plane);
}

void LightTargets::toAttachment(VkCommandBuffer cmd, Plane plane)
{
    state_->toAttachment(cmd, plane);
}

void LightTargets::copyIntoAccum(VkCommandBuffer cmd, VkImage source)
{
    state_->copyIntoAccum(cmd, source);
}

VkImageView LightTargets::copySceneBehind(VkCommandBuffer cmd)
{
    return state_->copySceneBehind(cmd);
}

void LightTargets::snapshot(VkCommandBuffer cmd, Snapshot which)
{
    state_->snapshot(cmd, which);
}

void LightTargets::stageCopies(const vkwsi::Frame& frame, VkCommandBuffer cmd)
{
    state_->stageCopies(frame, cmd);
}

void LightTargets::drain(const vkwsi::Frame& frame, std::array<std::vector<uint8_t>, rawCount>& out)
{
    state_->drain(frame, out);
}

void LightTargets::reset()
{
    state_->reset();
}

} // namespace gamevk
