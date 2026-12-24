#pragma once

// light_targets.h — N7 M1 A deferred-lighting attachments, Vulkan twin of the
// DX12 r5_native_light_targets.h contract (DX12 M1 pin fcef15e26).
//
// Author: GLM 5.3 Flash (Z.AI, T3 Code), 14 December 2026.
// AI-Model: GLM 5.3 Flash (glm-5.3-flash, z.ai).
// N71Targets2 revision: tracked per-plane toSampled/toAttachment transitions,
// robust begin/stage layouts, serial-ordering and fail-closed snapshot guards,
// also by GLM 5.3 Flash (Z.AI, T3 Code), 14 December 2026.
// N71Targets3 revision by Claude Sonnet 5.5 (claude-sonnet-5-5, Anthropic,
// Claude Code in T3 Code), 14 December 2026: null device/physical rejection,
// per-plane device ownership, all-or-nothing plane creation, device image
// limit validation, per-epoch beginFrame() requirement on the transition and
// recording helpers. No API or byte-layout change.
//
// Standalone game-module unit: no engine includes, only the Vulkan headers,
// the shared vkwsi frame type and the C++ standard library. C++20. Vulkan 1.3
// core (synchronization2 and dynamic rendering); CPU-recorded work only — the
// class never submits, never waits (no vkQueueSubmit, vkWaitForFences or
// vkDeviceWaitIdle), never creates queues, fences or command buffers, and
// keeps no global state. The caller owns fences, waits, the queue and every
// submission.
//
// One LightTargets is embedded later per main view per independently retired
// frame slot (the slot where the caller's presenter already waited the slot
// fence). It owns four device-local render-target planes plus six mapped
// readbacks; nothing else (no SDR/display swapchain resource is touched, the
// planes are fully independent of it).
//
// Planes (per retired slot, main view extent):
//   Albedo   R8G8B8A8_UNORM,
//   Position R16G16B16A16_FLOAT (oct xy, depth z, packed hemi/material w),
//   Accum    R16G16B16A16_FLOAT (deferred light accumulator),
//   Scene    R16G16B16A16_FLOAT (scene colour; sky prepopulates here).
// Each plane supports sampled, color-attachment, transfer-src and
// transfer-dst use. The class exposes one VkImageView per plane and a tracked
// transition helper; binding, pipelines and draws stay caller-owned.
//
// Mapped readbacks, produced only for sampled frames in this tight raw
// little-endian order (no clamping, bit-exact plane bytes):
//   main.position.raw main.albedo.raw main.accum.raw main.scene.raw
//   main.sky.raw      main.weather.raw
// sky.raw and weather.raw are two snapshots of the accum plane recorded
// before the direct pass: snapshot(Sky) right after the sky draw,
// snapshot(Weather) right after the weather/cloud draw. Both are required
// before stageCopies so every sampled frame yields the same six planes.
//
// Caller lifetime and fence preconditions (all must hold):
// - prepare() runs only at retired slot reuse, after the caller waited the
//   fence of the previous submission for this slot. One instance stays bound
//   to one frame slot for its whole life; the extent must always match the
//   recorded frame extent.
// - beginFrame()/snapshot() record on the caller's open command buffer;
//   snapshot() must run outside any rendering scope (between vkCmdEndRendering
//   and the next vkCmdBeginRendering) because it records a copy.
// - stageCopies() runs at the end of the same recording; read() of a plane
//   through a view afterwards is unrestricted (planes return to the colour
//   attachment layout with their contents intact).
// - drain() runs only after the caller waited the fence of the submission
//   that recorded stageCopies(). It only invalidates mapped memory and copies
//   bytes out; it never waits.
// - reset() runs only while no capture is pending and the device is idle for
//   this instance. Readbacks are retained across frames: only a resize,
//   reset() or destruction releases memory.
// - Every prepare() begins a new epoch: any earlier capture becomes
//   undrainable (stale). A sampled stage must be drained before the same slot
//   may prepare again; invalid prepare arguments are rejected without
//   touching state, so a pending sample survives an invalid reuse.
//
// Failures throw std::runtime_error with a stable "Vulkan LightTargets ..."
// message (same style as the other gamevk passes); nothing is recorded or
// mutated before a guard fires.

#include "vk_game_api.h"
#include "vkwsi.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace gamevk
{
class LightTargets
{
public:
    static constexpr uint32_t planeCount = 4;
    static constexpr uint32_t rawCount = 6;
    static constexpr uint32_t maxDimension = 16384;
    static constexpr uint64_t maxPixels = 33554432;

    // Owned planes in DX12 contract order (albedo, position, accum, scene).
    enum class Plane : uint32_t { Albedo = 0, Position = 1, Accum = 2, Scene = 3 };
    // The two pre-direct-pass accum snapshots, recorded in this order.
    enum class Snapshot : uint32_t { Sky = 0, Weather = 1 };
    // Tight readback order matching main.{position,albedo,accum,scene,sky,weather}.raw.
    enum class Raw : uint32_t { Position = 0, Albedo = 1, Accum = 2, Scene = 3, Sky = 4, Weather = 5 };

    // Throws "Vulkan LightTargets requires a valid device" / "... valid
    // physical device" for null handles, before any Vulkan call is made.
    LightTargets(VkPhysicalDevice physical, VkDevice device, vk_game::Log log);
    ~LightTargets();
    LightTargets(const LightTargets&) = delete;
    LightTargets& operator=(const LightTargets&) = delete;

    // Binds a new epoch on this instance's retired slot. Validates the frame
    // metadata fail-closed (slot match, positive extent within
    // maxDimension/maxPixels, extent equal to the frame extent, no pending
    // sample, strictly new serial) before changing any state. Rebuilds the
    // planes when the extent changed and creates the mapped readbacks when
    // sampled; readbacks persist unsampled and across resizes. A successful
    // call invalidates the previous capture: drain() stays rejected until the
    // next sampled stageCopies(). A device that cannot hold the planes at the
    // requested extent is rejected before anything is destroyed. If creation
    // fails after the mutation started (e.g. out of memory), every partially
    // created plane is released, the instance stays unready (every recording
    // entry point rejects as "before prepare") and the slot binding keeps its
    // previous serial, so the same slot may retry with a newer serial.
    void prepare(const vkwsi::Frame& frame, uint32_t width, uint32_t height, bool sampled);

    // True when planes already exist at this exact extent (caller fast path).
    bool matches(uint32_t width, uint32_t height) const;
    uint32_t width() const;
    uint32_t height() const;
    // kUnboundSlot until the first successful prepare().
    uint32_t slot() const;
    // Serial of the currently bound epoch (staged or drained).
    uint64_t serial() const;
    // True when the bound epoch carries mapped readbacks.
    bool sampled() const;
    // True when a sampled stageCopies() was recorded and not yet drained.
    bool pending() const;

    // Colour-attachment view of one plane. Fails closed on an unknown plane,
    // on an unbound instance and on a destroyed plane.
    VkImageView view(Plane plane) const;
    // The plane's image, for a pass that copies it. That pass leaves the plane
    // in the layout it found. Fails as view() does.
    VkImage image(Plane plane) const;

    // Tracked transition of all planes into the colour attachment layout.
    // Robust to whatever tracked layout each plane carries into the epoch:
    // UNDEFINED -> COLOR_ATTACHMENT_OPTIMAL for fresh planes (first use or
    // resize), COLOR_ATTACHMENT_OPTIMAL -> itself as the explicit ordering
    // point for reused planes, and SHADER_READ_ONLY_OPTIMAL ->
    // COLOR_ATTACHMENT_OPTIMAL when the previous epoch ended with the plane
    // sampled (toSampled). At most one call per epoch; a second call fails
    // closed. toSampled/toAttachment/snapshot/stageCopies all require this
    // call in the current epoch, including same-size reuse where the planes
    // already sit in a valid layout.
    void beginFrame(VkCommandBuffer cmd);

    // Tracked per-plane transitions for caller use outside rendering scopes.
    // toSampled moves one plane COLOR_ATTACHMENT_OPTIMAL ->
    // SHADER_READ_ONLY_OPTIMAL (colour-attachment write -> fragment-shader
    // read). toAttachment moves SHADER_READ_ONLY_OPTIMAL back to the colour
    // attachment layout (fragment-shader read -> colour-attachment
    // read/write), or records the explicit colour->colour WAW / load
    // ordering barrier when the plane already sits in the attachment layout
    // (consecutive clears or load-op writes of the same plane, which dynamic
    // rendering never orders implicitly). Both fail closed before recording.
    void toSampled(VkCommandBuffer cmd, Plane plane);
    void toAttachment(VkCommandBuffer cmd, Plane plane);

    // Copies the scene plane (the composited sky and clouds) into an image the
    // resolve can sample while it draws into the scene plane; returns its view.
    // Outside rendering, with the scene plane in attachment layout.
    VkImageView copySceneBehind(VkCommandBuffer cmd);

    // Replaces the accum plane with source (same extent and format, in
    // TRANSFER_SRC_OPTIMAL) and leaves the plane sampled. Outside rendering.
    void copyIntoAccum(VkCommandBuffer cmd, VkImage source);

    // Copies the accum plane into the sky or weather readback and returns the
    // plane to the colour attachment layout. Requires a sampled bound epoch,
    // both snapshots recorded at most once each and in sky-then-weather order
    // (sky draw first, weather/cloud draw second, both before the direct
    // pass). An unknown Snapshot enum is rejected before any state is
    // mutated. Records barriers plus one tight whole-image copy; the accum
    // plane may start from the attachment or shader-read layout.
    void snapshot(VkCommandBuffer cmd, Snapshot which);

    // Ends the recording side of a sampled epoch: transitions each plane
    // from its current tracked layout (colour attachment or shader read) ->
    // transfer-src -> readback copy -> colour attachment, then makes
    // every readback write visible to the host. Requires both snapshots, the
    // bound epoch's exact frame and no earlier stage in this epoch. Marks the
    // capture pending; drain() rejects until it.
    void stageCopies(const vkwsi::Frame& frame, VkCommandBuffer cmd);

    // Copies the six tight raw planes out of the mapped readbacks. Requires
    // the bound epoch's exact frame (anything else is a stale drain) and a
    // pending staged capture; consumes the pending state on success. Runs
    // only after the caller waited the submission fence; never waits.
    void drain(const vkwsi::Frame& frame, std::array<std::vector<uint8_t>, rawCount>& out);

    // Releases everything owned. Requires no pending capture; the device must
    // be idle for this instance. Idempotent.
    void reset();

    static constexpr uint32_t kUnboundSlot = UINT32_MAX;

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
