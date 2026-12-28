#pragma once

// deferred_model_assets.h — N7 M1 deferred animated-surface asset residency,
// Vulkan twin of the DX12 ModelCache in
// ogsr_engine/Layers/xrRenderDX10/r5_native_models.h (DX12 M1 baseline
// fcef15e26, read via git show only).
//
// Author: GLM 5.3 Flash (Z.AI, model ID glm-5.3-flash, T3 Code), 14
// December 2026. AI-Model: GLM 5.3 Flash (glm-5.3-flash, z.ai).
// Corrections (coord-model-fixes.md): Gemini 4 Hydrogen (Medium), 15 December
// 2026.
// Coordination brief: coord-model-gpu.md, GPT-6.3 Astra (Codex). DX12
// provenance: ModelCache/Upload residency shape, first-miss validation,
// budget accounting and exactly-once uploads mirror r5_native_models.h by
// Muse Spark (Meta, T3 Code) at the pinned baseline fcef15e26; the bind-side
// contracts the residency feeds are r5_native_model_bind.h, r5_native_rigid.h
// and r5_native_skin.h (Muse Spark (Meta, T3 Code)), same pin. ABI 12:
// vk_game_api.h carries the N4.x surface work of Amazon Ergo 1.0 (Bedrock
// US) and the N6 stream work of Gemini 4 Hydrogen (Medium); the deferred
// packet ABI 12 is GLM 5.3 Flash (Z.ai, T3 Code) with the Claude Sonnet 5.5
// correction (brief GPT-6.3 Astra), the static hemisphere extension by
// GLM 5.3 Flash (Z.ai, T3 Code) and the hemisphere catalog count agreement
// by Gemini 4 Hydrogen (Medium); staged as workers/N71ProducerFix. vkwsi
// frame type: Claude Sonnet 5.5 (Claude Code); flat UI slot count: GPT-6.2
// Sol (Codex) with N5.2 retirement by Gemini 4 Hydrogen (Medium); shared
// mapped-buffer helpers: GPT-6.2 Sol (Codex), shared with world submissions
// by GPT-6.3 Astra (Codex). Portable contracts: level_model_assets.h,
// level_model_surface.h and level_texture.h by Muse Spark (Meta, T3 Code)
// and GLM-5.3-flash (T3 Code).
//
// One DeferredModelAssets per deferred main view, owned beside that view's
// other deferred passes across exactly Ui::slotCount separately fenced frame
// slots. It caches the immutable per-level animated-surface assets — the
// full 32-byte replica vertex buffers (stream 0 rigid, 1 skin, 2 hands) and
// the sampled stage images referenced by the packet — up to the original
// level_model_assets.h limits (maxImages, maxGeometries, maxTextureBytes,
// maxGeometryBytes, maxImageBytes). Nothing is evicted: like the DX12 cache,
// a level's immutable assets stay resident until the instance dies with the
// level. Entries are keyed by content (geometry FNV-1a 64 hash over the full
// 32-byte stream; image texel hash plus normalized name), never by a borrowed
// address; equal keys with conflicting shape are rejected as alias
// conflicts.
//
// The class owns a pimpl via unique_ptr and is noncopyable/nonmovable; the
// device stays valid until the caller waits idle and destroys it. It never
// submits, never waits and never touches the swapchain; the only Vulkan work
// is host-side allocation plus copies and barriers recorded on the caller's
// frame.cmd during prepare(), which runs after the slot's fence retirement
// and outside any dynamic rendering scope. validate() runs before presenter
// acquisition, builds no GPU state and mutates no slot. prepare() re-runs
// the same fail-closed proof, then uploads each new image and replica VB
// exactly once through bounded staging and pooled device-local vertex-buffer
// arenas (all arenas ensured before any copy is recorded), and records the
// transfer->shader-read and transfer->vertex-input barriers that make
// everything readable for the later draw recording. geometry() and image()
// only return prepared entries for the same serial+slot as the last
// successful prepare on that slot; no sampling readbacks, no waits. Every
// failure throws std::runtime_error before any slot state or GPU object
// mutates; a failed construction releases every handle it created. No
// borrowed scene, packet or texel pointer is retained past a call: staging
// bytes are copied at prepare time and entries keep only owned handles and
// scalar shape words.

#include "vk_game_api.h"
#include "vk_deferred_packet.h"
#include "vkwsi.h"

#include <cstdint>
#include <memory>

namespace gamevk
{
class DeferredModelAssets
{
public:
    // One replica vertex-buffer suballocation: a whole arena buffer plus the
    // byte offset of the full 32-byte-row replica stream of one draw.
    struct Replica { VkBuffer buffer; VkDeviceSize offset; };

    // Throws "Vulkan DeferredModelAssets requires a valid device" / "... a
    // valid physical device" for null handles, before any Vulkan call is
    // made. Probes the six allowed stage formats (BC1/BC2/BC3, RGBA8, BGRA8,
    // BGRX8 per the model validator) for sampled + transfer support and BC
    // compression; any failure throws before the instance exists.
    // equipmentHands: stream 2 is first-person equipment, where each binding
    // is checked by its own material (Hud as hands, Classic and Flat not).
    DeferredModelAssets(VkPhysicalDevice physical, VkDevice device, vk_game::Log log, bool equipmentHands = false);
    ~DeferredModelAssets();
    DeferredModelAssets(const DeferredModelAssets&) = delete;
    DeferredModelAssets& operator=(const DeferredModelAssets&) = delete;

    // Texel bytes of the images all live instances hold, for the memory log.
    static uint64_t residentImageBytes();

    // Full fail-closed consistency proof of the whole frame's model-surface
    // residency; const, slot-free, no GPU state, safe before presenter
    // acquisition. Checks generation agreement, stream counts and pointers,
    // per-binding validateBinding-equivalent scalar rules (exact float
    // bounds and the non-PN zero fields), the hands pairing per stream,
    // replica row counts against the same-ordinal N6 draw's full VB count,
    // stage image presence in order with the deferredImageUnused sentinel
    // beyond each mode's stage count, bounded valid names, mip-chain sizes
    // from level_texture::layout, uint32 bounds and overflow, and the
    // maxImages/maxGeometries/maxTextureBytes/maxGeometryBytes/maxImageBytes
    // budgets over the union of resident and packet entries. Texels and full
    // 32-byte vertices are rehashed on first cache fill and on all sampled
    // views (scene.capturePlay >= 0); shape is validated on every call
    // including cache hits. Alias conflicts reject.
    void validate(const vk_game::FlatScene& scene, const vk_game::DeferredPacket& packet) const;

    // Validates, then uploads every not-yet-resident image and replica VB
    // exactly once. Requires a retired frame slot outside dynamic rendering:
    // valid recording command buffer, slot below Ui::slotCount, per-slot
    // serial strictly increasing (zero valid, gaps legal). All arenas and
    // image memory are ensured before any copy is recorded; staging is
    // bounded by the tight mip sizes of exactly this prepare's new bytes and
    // reused per slot across its retired frames. Readability is guaranteed
    // by the recorded transfer->shader and transfer->vertex barriers. No GPU
    // work happens before the complete frame validates; no vkCmd is recorded
    // against a null or released handle.
    void prepare(const vkwsi::Frame& frame, const vk_game::FlatScene& scene,
        const vk_game::DeferredPacket& packet);

    // The prepared replica VB suballocation for one draw: stream 0 rigid,
    // 1 skin, 2 hands by packet ordinal. Throws unless the frame is the
    // prepared serial+slot and the entry was prepared. Stride is the fixed
    // 32-byte level_model_surface::Vertex.
    Replica geometry(const vkwsi::Frame& frame, uint32_t stream, uint32_t ordinal) const;

    // The prepared sampled view for one packet model-image index. BGRX8
    // views force the undefined fourth channel to read as alpha ONE. Throws
    // unless the frame is the prepared serial+slot, the index is in range
    // and the entry was prepared.
    VkImageView image(const vkwsi::Frame& frame, uint32_t packetIndex) const;

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
