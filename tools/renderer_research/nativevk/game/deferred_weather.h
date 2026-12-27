// deferred_weather.h - N7 M1 native weather pass, Vulkan twin of the DX12
// r5_native_weather.h contract (dx12-native-level pin 062853b05; baseline
// 7c2c57eff A plus fdea8755f review corrections and 062853b05 environment
// cube forwarding, reached through git show only).
//
// Author: GLM 5.3 Flash (Z.AI, T3 Code), 14 December 2026.
// AI-Model: GLM 5.3 Flash (glm-5.3-flash, z.ai).
// N71WeatherPass2 revision by Gemini 4 Hydrogen (gemini-4-hydrogen, Google
// Antigravity in T3 Code), 14 December 2026: preflighted staging arena and
// cache capacity, rehash on cache hits, 16-byte/BC-aligned staging slices,
// pin-before-evict, optional-backed serial 0 / max-serial tracking,
// exception-safe upload/cache cleanup, and VSSky module + cache destruction
// fixes. No API change.
// N71Preflight revision by GLM 5.3 Flash (glm-5.3-flash, Z.AI, T3 Code),
// 15 December 2026: added the CPU-only pre-acquire static validate() over
// every structural packet check record() applies (geometry, generation,
// images, input lengths, bounds, flags, hashes including stale hits), with
// the compact weather image array range-checked before any image indexing;
// no existing entry point, ABI or frozen byte changes.
// DX12 provenance preserved: r5_native_weather.h and level_weather_shader.h
// by Muse Spark 1.3 (T3 Code harness); level_weather.h by Muse Spark (Meta,
// T3 Code). Deferred packet ABI 12 by GLM 5.3 Flash (Z.ai) with the
// corrections by Claude Sonnet 5.5 (Anthropic). Vulkan-side contracts
// (light targets, buffers, wsi frame) keep their original authors.
//
// Standalone game-module unit: no engine includes, only the Vulkan headers,
// the shared vkwsi frame type, the ABI 12 packet headers and the C++
// standard library. C++20, Vulkan 1.3 core (synchronization2 and dynamic
// rendering); CPU-recorded work only - the class never submits, never waits
// (no vkQueueSubmit, vkWaitForFences or vkDeviceWaitIdle), never creates
// queues, fences or command buffers, and keeps no global state. The caller
// owns fences, waits, the queue and every submission.
//
// One DeferredWeather is owned per level generation next to that view's
// LightTargets. It owns exactly Ui::slotCount independently retired frame
// slots of mutable state (mapped constants/geometry/staging buffers and
// descriptor sets) plus one content-addressed device-local texture cache
// shared by the slots. record() runs on the caller's open command buffer,
// outside any rendering scope, after the caller prepared and began the
// frame's LightTargets epoch and after the slot's fence wait.
//
// Per record(): upload new weather textures mip0 (BC1/BC2/BC3 and
// BGRA8/RGBA8 UNORM via the level_weather::Format numbering; six faces for
// cubes, one for cloud maps) through the recording slot's staging arena
// into device-local images; fill the slot's 512-byte WeatherConstants pair
// (sky at +0, dome at +256); draw the real sky then the optional cloud dome
// into Accum with dynamic rendering (sky pass clears, cloud pass loads;
// clouds blend SRC_ALPHA / ONE_MINUS_SRC_ALPHA on RGB with ONE / ZERO on
// alpha, sky and composite write unblended); capture both accum snapshots
// through LightTargets on sampled frames only (including when clouds are
// absent); leave Accum SHADER_READ_ONLY_OPTIMAL and composite it into Scene
// with VSFull+PSFull (scratch load, pow(max(rgb,0),2.2), alpha 1), leaving
// Scene COLOR_ATTACHMENT_OPTIMAL. Returns the two environment mip0 cube
// views for the same-frame deferred resolve; the sky cubes are never
// substituted for them.
//
// Validation is fail-closed and mirrors level_weather semantics on the
// borrowed packet: weather activity, generation agreement, layer shapes
// (12/60 fixed sky, 3..65535 x 3..393216 dome with zero directions and
// nonnegative y), finite matrices and vertices, in-bounds indices, format
// and byte spans, and cube/2D layer references through valid packet image
// indices. Cache keys are name, hash, format, extent and cube - never the
// borrowed pointer; new or changed entries recompute the FNV-1a hash over
// the borrowed bytes before upload. Retained textures are only evicted at
// a bound breach, and never while the slot that last referenced them is
// still in flight (a slot's references retire when that slot next records,
// which the caller's fence wait makes safe). Failures throw
// std::runtime_error with a stable "Vulkan DeferredWeather ..." message
// before any slot mutation; partial construction and pipeline failures
// release every handle they created. The caller waits idle before
// destruction.

#include "ui.h"
#include "light_targets.h"
#include "vk_deferred_packet.h"
#include "vkwsi.h"

#include <array>
#include <cstdint>
#include <memory>

namespace gamevk
{
// R4's sun disc (effects_sun), drawn into the weather scratch image after the
// sky and before the clouds: encoded values, before the 2.2 power. Blend
// srcalpha/one on colour and alpha. Author: Claude Sonnet 5.6.
struct SunDisc
{
    float viewProjection[16]; // the view's, as the display sprite takes it
    float corners[4][4];      // world xyz, w = 1; a strip
    float color[4];
    VkImageView image;
    VkSampler sampler; // smp_base: the level sampler (anisotropy and mip bias)
    uint32_t blend = 0; // level_display::SourceBlend: 0 effects\sun, 1 effects\moon
};

class DeferredWeather
{
public:
    // Exactly the flat UI's independently retired frame slots.
    static constexpr uint32_t slotCount = Ui::slotCount;
    static constexpr uint32_t maxDimension = LightTargets::maxDimension;
    static constexpr uint64_t maxPixels = LightTargets::maxPixels;

    // Throws "Vulkan DeferredWeather requires a valid device/physical
    // device" for null handles, then fail-closed on missing sampler
    // anisotropy or BC compression, on any weather format lacking sampled
    // + transfer support (2D and cube), and on any pipeline creation
    // failure, releasing everything created so far.
    // levelSampler is the level textures' sampler (R4's smp_base); the clouds use it.
    DeferredWeather(VkPhysicalDevice physical, VkDevice device, const VkSamplerCreateInfo& levelSampler,
        vk_game::Log log);
    ~DeferredWeather();
    DeferredWeather(const DeferredWeather&) = delete;
    DeferredWeather& operator=(const DeferredWeather&) = delete;

    // Records the whole weather graph for one retired slot's frame:
    // validation first (frame slot/serial/extent against the prepared
    // LightTargets epoch, no pending drain, strictly increasing serial,
    // full packet weather check), then staging uploads, slot buffers and
    // descriptors, then the three rendering scopes described above. The
    // returned views borrow the texture cache: they stay valid through the
    // frame's submission and are read by the deferred resolve only in this
    // recording. Throws std::runtime_error on any violation without
    // mutating the slot.
    // disc: null when R4 draws none.
    std::array<VkImageView, 2> record(const vkwsi::Frame& frame,
        LightTargets& targets, const vk_game::DeferredPacket& packet, const SunDisc* disc);

    // The disc alone, in its own rendering scope over an FP16 colour attachment
    // already in COLOR_ATTACHMENT_OPTIMAL. record() uses it; the offscreen pass
    // also calls it at the wrong places as planted faults. One call per slot and
    // recording.
    void drawSunDisc(VkCommandBuffer cmd, uint32_t slot, VkImageView target, VkExtent2D extent,
        const SunDisc& disc);

    // The weatherSky cube views of this slot's last record(), borrowed from the
    // texture cache for the same span as record()'s views; null before it.
    std::array<VkImageView, 2> skyViews(uint32_t slot) const;

    // CPU-only pre-acquire validation of the borrowed packet: every
    // structural check record() applies before any slot state mutates —
    // weather activity, generation agreement, finite nonnegative time,
    // layer shapes (12/60 fixed sky, 3..65535 x 3..393216 dome with zero
    // directions and nonnegative y), finite matrices and vertices,
    // in-bounds indices, format/edge/face/byte-span arithmetic, and the
    // compact weather image array. The array range (1..4 entries without
    // clouds, 1..6 with) is checked before any image indexing, every entry
    // must be referenced by some layer, aliasing is allowed, and unused
    // sentinels are required while clouds are off. The FNV-1a rehash over
    // the borrowed bytes runs after the shape guards, so stale bytes fail
    // closed exactly like a record() cache hit. Requires no GPU, no
    // handles and no instance, mutates nothing, and throws
    // std::runtime_error with the exact record() messages on failure.
    static void validate(const vk_game::DeferredPacket& packet);

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
