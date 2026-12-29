#pragma once

// r5_native_skin.h — N6 M2 (A): native D3D12 side of the skinned-mesh
// diagnostic overlay.
//
// Standalone header-only unit. No PCH, no engine includes — only the
// Windows SDK, WRL, the C++ standard library, the frozen shared
// level_skin.h / level_skin_shader.h interfaces and the sibling
// arena/shader units. C++20, NOMINMAX, namespace r5::native. Single
// render thread; no exceptions escape.
//
// The producer's stream type is level_skin::Stream (frozen N6 M2
// interface, owned by level_skin.h): active, generation, draws[] with
// object, lifetime, model, child, mesh, first, count, vertices,
// influences, boneCount, history, world[16], previous[16], shared
// immutable geometry and current/previous palettes. Compile-time checks
// below pin the vertex and matrix ABI the input layout relies on, plus
// the 48-byte bone rows the b1 palette upload relies on.
//
// N6 M3 hands (A): the first-person hand overlay reuses this pass
// unchanged — same shared HLSL, same b0/b1 layout and motion diagnostic,
// same bounded mesh cache and arena discipline, no second PSO or root
// signature. recordHands() issues a level_skin::Stream of main-view arm
// draws with the separate ID space kIdHighBitHands (0xE0000000u | cursor)
// so the native caller submits hands immediately after the world skin
// pass into the same ID/colour/depth targets. Issued hands serialize
// through receipt(), the same headerless LE grammar as the .skin body,
// so the caller writes the sampled main.hands file from the same
// IssuedDraw vector.
//
// Placement: the caller issues record() after the rigid pass with the
// same viewport, scissor and MRT bindings still set. record() sets its
// own root signature and PSO, so after a frame that drew at least one
// skin draw the caller must restore its own root signature and PSO.
// Inactive streams cost no GPU work at all: no pipeline compile, no
// uploads, no state changes.
//
// Deferred G-buffer mode (Worker K): passing a non-null deferredView to
// record()/recordHands() selects a separate three-target pipeline (same
// ID R32_UINT, same neutral base/gloss RGBA8, plus the PackPosition
// RGBA16F plane) with the same position, coverage, ID, depth, real
// skinned normals (rotated to view space), hands near-range behavior,
// palette and prior transforms. The caller keeps one SkinPass instance
// per mode; the first non-empty record pins the mode and any later
// opposite-mode record fails with E_UNEXPECTED until reset(). See
// record() for the pointer contract and the neutral-calibration and HUD
// limitations.
//
// N7 M1 deferred animated models (Worker K): the deferred variant now
// shades the full model (Worker C deferredSource plus the shared model
// fragment, entries VSDeferred/PSDeferred) and every non-empty deferred
// record requires the resident ModelCache and exactly one
// level_model_surface::Binding per draw (hands records validate with the
// hands pairing and zero the b2 translation). See record()/recordHands()
// and r5_native_model_bind.h. Legacy paths are untouched.
// N7 M4 first-person equipment (A) reuses the hands model constants and
// viewport with the independent 0xF0000000 ID range.
// Author: Muse Spark (Meta, T3 Code).
// Equipment integration by mai-code-2 (GitHub Copilot, T3 Code).
//
// Per issued draw (GPU issue order, dense 0-based cursor): the draw's
// mesh VB/IB come from a bounded per-level cache keyed by the
// producer's validated mesh id (draw.mesh, the FNV-1a of the whole
// immutable payload, already re-checked by level_skin::validate at
// enqueue) as a bucket filter, then a full payload byte compare
// against CPU-owned bytes on match — never pointer or hash alone. One
// b0 constant buffer carrying the view projection, the draw
// world/previous matrices and the MRT id (0xC0000000u | cursor) plus
// one b1 palette buffer carrying the current then previous bone rows
// are bound by GPU virtual address — no descriptors — and the draw is
// issued indexed with (count, first, base 0). Every successfully issued
// draw appends one
// IssuedDraw to the caller's vector in issue order; receipt()
// serializes that vector to the 47+24*boneCount-words-per-draw raw LE
// file body at retire time.
//
// The shared fixed-signature PipelineCache represents single-b0 shaders
// only, while the frozen contract requires b0 (208 bytes) plus b1
// (12,288 bytes) here, so this pass serializes its own minimal signature
// with two root CBVs and creates its single PSO directly — same
// descriptor-free root-CBV discipline, same compile flags (strictness +
// O3) and same MRT/depth/rasterizer contract as the rigid pass. The
// vertex shader is shared HLSL; only its reflection is re-checked here.
//
// Lifetime: cached mesh resources stay alive in this object until drain()
// or reset(); both run only after GPU idle. No staging is retained:
// uploads are mapped write-only, filled once and unmapped immediately,
// while later equality uses the CPU-owned comparison bytes.
// drain() clears the mesh cache at the successful idle drain boundary and
// never waits. reset() additionally releases the PSO and root signature.
// The cancel path (abandon) releases nothing: the cache keeps every
// in-flight resource alive, so a poisoned frame cannot free GPU-visible
// memory. Resizing a view target touches no cached mesh: meshes are
// resolution-independent. Failure model: bad pointers report E_POINTER,
// malformed stream data reports E_INVALIDARG, exhausted arena, cache caps
// or host allocation reports E_OUTOFMEMORY. Shader compile, reflection
// and PSO creation failures propagate. Failed calls append nothing
// further and leave the generation out parameter zeroed; the caller
// poisons its sticky HRESULT.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "r5_native_cull.h"
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "../../Include/level_equipment.h"
#include "../../Include/level_gbuffer_shader.h"
#include "../../Include/level_object_velocity_shader.h"
#include "../../Include/level_skin.h"
#include "../../Include/level_skin_shader.h"
#include "r5_native_arena.h"
#include "r5_native_pipeline.h"
#include "r5_native_model_bind.h"
#include "r5_native_shader.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

class SkinPass
{
public:
    static constexpr std::uint32_t kIdHighBit = 0xC0000000u;
    // N6 M3: separate MRT id space for the hand overlay. Cursor stays
    // below kMaxDraws, so (id & 0x1FFFFFFFu) recovers the dense ordinal
    // and the two spaces never collide.
    static constexpr std::uint32_t kIdHighBitHands = 0xE0000000u;
    static_assert(level_equipment::kIdBase == 0xF0000000u);
    static constexpr std::size_t kMaxDraws = 4096;
    static constexpr std::size_t kMaxVertices = 65536;
    static constexpr std::size_t kVertexBytes = 48;
    static constexpr std::size_t kMaxBones = 128;
    static constexpr std::size_t kPaletteBytes = 12288;
    static constexpr std::size_t kReceiptFixedWords = 47;
    // Per-level cache bounds, matching the observed Cordon model variety
    // (59 distinct skinned part names in one archived main view, more in
    // approach) with headroom. kMaxCachedMeshes caps distinct verified
    // mesh identities and kMaxCachedBytes caps their logical VB+IB
    // payload bytes. The CPU-owned comparison copy and the upload
    // resources' physical backing are extra, deliberately not counted
    // and never reserved in advance: an entry only allocates once its
    // payload is actually uploaded. A runaway list fails closed with
    // E_OUTOFMEMORY instead of growing without bound.
    static constexpr std::size_t kMaxCachedMeshes = 4096;
    static constexpr std::uint64_t kMaxCachedBytes = 256ull * 1024ull * 1024ull;

    // One actually issued draw, in GPU issue order. Plain data: the
    // retire path serializes these with no further GPU or stream access.
    // Only palette entries [0, boneCount) are valid.
    struct IssuedDraw
    {
        std::uint32_t object = 0;
        std::uint32_t lifetime = 0;
        std::uint64_t model = 0;
        std::uint32_t child = 0;
        std::uint64_t mesh = 0;
        std::uint32_t first = 0;
        std::uint32_t count = 0;
        std::uint32_t vertices = 0;
        std::uint32_t influences = 0;
        std::uint32_t boneCount = 0;
        bool history = false;
        float world[16]{};
        float previous[16]{};
        level_skin::Bone palette[kMaxBones]{};
        level_skin::Bone previousPalette[kMaxBones]{};
    };

    // Per-instance pipeline mode. The first non-empty record (world or
    // hands) pins it; a later opposite-mode record fails until reset().
    // Inactive and empty streams never pin and accept either mode.
    enum class Mode : std::uint8_t
    {
        Unset,
        Legacy,
        Deferred,
    };

    SkinPass() = default;
    SkinPass(const SkinPass&) = delete;
    SkinPass& operator=(const SkinPass&) = delete;

    static_assert(sizeof(level_skin::Vertex) == kVertexBytes,
        "level_skin::Vertex must be 48 bytes (position + normal + joints + weights)");
    static_assert(offsetof(level_skin::Vertex, position) == 0,
        "level_skin::Vertex.position must start at 0");
    static_assert(offsetof(level_skin::Vertex, normal) == 12,
        "level_skin::Vertex.normal must start at 12");
    static_assert(offsetof(level_skin::Vertex, joints) == 24,
        "level_skin::Vertex.joints must start at 24");
    static_assert(offsetof(level_skin::Vertex, weights) == 32,
        "level_skin::Vertex.weights must start at 32");
    static_assert(sizeof(level_skin::Bone) == 48,
        "level_skin::Bone must be 48 bytes (3 float4 rows)");
    static_assert(sizeof(level_skin::Palettes) == kPaletteBytes,
        "level_skin::Palettes must be 12288 bytes (2*128 bones)");
    static_assert(sizeof(level_skin::Draw::world) == 16 * sizeof(float),
        "level_skin::Draw::world must be 16 floats");
    static_assert(sizeof(level_skin::Draw::previous) == 16 * sizeof(float),
        "level_skin::Draw::previous must be 16 floats");

    // Issues every draw of an active stream in order. Clears issued and
    // zeroes generation first; on success generation carries the stream
    // generation and drew reports whether any draw was issued (false for
    // empty streams, which still carry the generation). Inactive streams
    // return S_OK immediately with empty output: zero GPU cost. The
    // caller validates the stream first (level_skin::validate at
    // enqueue); the per-draw fail-closed checks below stay as defense in
    // depth.
    //
    // The optional LAST argument selects the deferred G-buffer pipeline:
    // null (the default) keeps the original two-target diagnostic exactly;
    // non-null points at view.lighting.view[16] row-major (all 16 floats
    // finite, else E_INVALIDARG) and records the three-target variant
    // instead: SV_Target0 carries the same MRT id, Target1 the neutral
    // base/gloss calibration (RGB 0.5, gloss 0), Target2 the
    // level_gbuffer::PackPosition of the normalized view-space normal, the
    // interpolated clip W as positive view depth, and neutral hemi 0.5 /
    // material 0. Only the lighting-view rotation columns are consumed;
    // translation is never applied to normals. There are no dynamic
    // material inputs in N6, so this first instrumentation hard-codes the
    // neutral calibration (no motion tint); real per-draw material data is
    // still missing and must extend the stream, receipts and uploads
    // together. HUD (hands) pixels reuse the same world rotation columns as
    // an approximation: full HUD reconstruction needs the hands
    // view/projection chain, which this pass does not take.
    //
    // The caller keeps separate SkinPass instances per mode. The first
    // non-empty record (world or hands) pins the instance mode; a later
    // record with the opposite mode fails with E_UNEXPECTED and appends
    // nothing. Inactive and empty streams never pin and accept either
    // mode. reset() unpins.
    //
    // N7 M1 model arguments (appended after deferredView, both default
    // null so legacy calls compile unchanged): a non-empty deferred
    // record requires both a resident ModelCache and exactly one Binding
    // per draw (null models/bindings report E_POINTER, size mismatches
    // E_INVALIDARG); legacy records never consume them and fail closed
    // with E_INVALIDARG when either is non-null. Empty draws stay valid
    // with zero work and no model requirement.
    HRESULT record(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        FrameArena* arena, const float viewProjection[16],
        const level_skin::Stream& stream, std::vector<IssuedDraw>& issued,
        std::uint32_t& generation, bool& drew,
        const float* deferredView = nullptr, ModelCache* models = nullptr,
        const std::vector<level_model_surface::Binding>* bindings = nullptr)
    {
        return recordImpl(device, list, arena, viewProjection, stream,
            issued, generation, drew, kIdHighBit, deferredView, models,
            bindings, false);
    }

    // N6 M3 hands issue (A): identical to record() — same HLSL, same b0
    // constants and b1 palette uploads, same mesh cache and arena budget,
    // no second PSO in legacy mode — except the MRT id word carries
    // kIdHighBitHands (0xE0000000u | cursor). The caller submits
    // immediately after the world skin pass into the same targets and
    // validates first (level_hands::validate on the owning view, which
    // reuses level_skin::validate); the hands projection must
    // additionally be finite. Issued draws serialize through receipt()
    // exactly like skin. The optional LAST argument selects the same
    // deferred G-buffer pipeline as record() (same pointer contract, same
    // per-mode instances, same neutral calibration); the hands near-range
    // behavior is unchanged — the projection finiteness gate below stays
    // exactly as it was, and full hands depth-range validation stays with
    // the caller-side level_hands::validate. The deferred rotation columns
    // are only an approximation for HUD normals (see record()). The
    // appended models/bindings arguments behave as in record(), except
    // bindings validate with the hands pairing and the b2 translation
    // stays zero.
    HRESULT recordHands(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        FrameArena* arena, const float handsProjection[16],
        const level_skin::Stream& hands, std::vector<IssuedDraw>& issued,
        std::uint32_t& generation, bool& drew,
        const float* deferredView = nullptr, ModelCache* models = nullptr,
        const std::vector<level_model_surface::Binding>* bindings = nullptr)
    {
        if (hands.active && handsProjection != nullptr)
        {
            for (unsigned i = 0; i < 16; ++i)
            {
                if (!std::isfinite(handsProjection[i]))
                    return E_INVALIDARG;
            }
        }
        return recordImpl(device, list, arena, handsProjection, hands,
            issued, generation, drew, kIdHighBitHands, deferredView,
            models, bindings, true);
    }

    // Blended mapHUD leaves must see exactly the hand depth written before
    // them. Replay contiguous ranges while retaining each stream's own IDs.
    HRESULT recordParticleHud(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        FrameArena* arena, const level_view::View& view, ModelCache* models,
        std::vector<IssuedDraw>& arms, std::uint32_t& armGeneration,
        std::vector<IssuedDraw>& items, std::uint32_t& itemGeneration)
    {
        if (!view.hands.active || !view.equipment.active ||
            view.equipmentBindings.size() != view.equipment.draws.size())
            return E_INVALIDARG;
        std::uint32_t hand = 0, item = 0;
        bool drew = false;
        const auto handsUntil = [&](std::uint32_t end) {
            return recordImpl(device, list, arena, view.handsProjection, view.hands,
                arms, armGeneration, drew, kIdHighBitHands, view.lighting.view,
                models, &view.modelSurface.hands, true, hand, end);
        };
        while (item < view.equipmentBindings.size())
        {
            const auto next = view.equipmentBindings[item].handsBefore;
            if (next < hand || next > view.hands.draws.size())
                return E_INVALIDARG;
            if (next > hand)
            {
                const HRESULT hr = handsUntil(next);
                if (FAILED(hr))
                    return hr;
                hand = next;
            }
            const auto first = item++;
            while (item < view.equipmentBindings.size() &&
                view.equipmentBindings[item].handsBefore == hand)
                ++item;
            const HRESULT hr = recordImpl(device, list, arena, view.handsProjection,
                view.equipment, items, itemGeneration, drew, level_equipment::kIdBase,
                view.lighting.view, models, &view.equipmentBindings, true, first, item);
            if (FAILED(hr))
                return hr;
        }
        return handsUntil(static_cast<std::uint32_t>(view.hands.draws.size()));
    }

    // N7 M4 equipment (A): first-person equipment is an exact deferred-HUD
    // variant of the hands path. It uses the same projection, viewport,
    // model constants and a separate ID range, including OGSR model materials.
    HRESULT recordEquipment(ID3D12Device* device,
        ID3D12GraphicsCommandList* list, FrameArena* arena,
        const float handsProjection[16],
        const level_skin::Stream& equipment, std::vector<IssuedDraw>& issued,
        std::uint32_t& generation, bool& drew, const float* deferredView,
        ModelCache* models,
        const std::vector<level_model_surface::Binding>* bindings)
    {
        issued.clear();
        generation = 0;
        drew = false;
        if (deferredView == nullptr)
            return E_INVALIDARG;
        if (handsProjection != nullptr)
        {
            for (unsigned i = 0; i < 16; ++i)
            {
                if (!std::isfinite(handsProjection[i]))
                    return E_INVALIDARG;
            }
        }
        if (bindings != nullptr)
        {
            for (const level_model_surface::Binding& binding : *bindings)
                if (!level_equipment::supports(binding.mode))
                    return E_INVALIDARG;
        }
        return recordImpl(device, list, arena, handsProjection, equipment,
            issued, generation, drew, level_equipment::kIdBase, deferredView,
            models, bindings, true);
    }

    // Serializes issued draws (GPU issue order) to the raw LE file body:
    // 47 fixed words per draw — ordinal, object, lifetime, modelLo/Hi,
    // child, meshLo/Hi, first, count, vertices, influences, boneCount,
    // history, generation, then world[16] and previous[16] float bits —
    // followed by the current palette (boneCount*12 words) and the
    // previous palette (boneCount*12 words). Empty input yields empty
    // output. Throws std::length_error on oversized input, may throw
    // std::bad_alloc; the caller converts to HRESULT.
    static std::string receipt(
        const std::vector<IssuedDraw>& draws, std::uint32_t generation)
    {
        if (draws.size() > kMaxDraws)
            throw std::length_error("skin receipt too large");
        std::uint64_t words = 0;
        for (const IssuedDraw& draw : draws)
        {
            if (draw.boneCount == 0 || draw.boneCount > kMaxBones)
                throw std::length_error("skin receipt too large");
            const std::uint64_t drawWords = kReceiptFixedWords +
                24ull * static_cast<std::uint64_t>(draw.boneCount);
            if (words > std::numeric_limits<std::uint64_t>::max() - drawWords)
                throw std::length_error("skin receipt too large");
            words += drawWords;
        }
        if (words > std::numeric_limits<std::size_t>::max() / sizeof(std::uint32_t))
            throw std::length_error("skin receipt too large");
        std::string bytes;
        bytes.reserve(static_cast<std::size_t>(words) * sizeof(std::uint32_t));
        std::uint32_t ordinal = 0;
        for (const IssuedDraw& draw : draws)
        {
            appendLe32(bytes, ordinal++);
            appendLe32(bytes, draw.object);
            appendLe32(bytes, draw.lifetime);
            appendLe64(bytes, draw.model);
            appendLe32(bytes, draw.child);
            appendLe64(bytes, draw.mesh);
            appendLe32(bytes, draw.first);
            appendLe32(bytes, draw.count);
            appendLe32(bytes, draw.vertices);
            appendLe32(bytes, draw.influences);
            appendLe32(bytes, draw.boneCount);
            appendLe32(bytes, draw.history ? 1u : 0u);
            appendLe32(bytes, generation);
            for (float value : draw.world)
                appendBits(bytes, value);
            for (float value : draw.previous)
                appendBits(bytes, value);
            for (std::uint32_t b = 0; b < draw.boneCount; ++b)
                for (float value : draw.palette[b].rows)
                    appendBits(bytes, value);
            for (std::uint32_t b = 0; b < draw.boneCount; ++b)
                for (float value : draw.previousPalette[b].rows)
                    appendBits(bytes, value);
        }
        return bytes;
    }

    // Releases every cached mesh (unmaps staging first). Call only after
    // GPU idle: in-flight draws may still read these resources.
    void drain()
    {
        // Uploads are unmapped immediately after writing, so there is
        // nothing to unmap here: dropping the cache releases every GPU
        // resource and its CPU-owned comparison bytes together.
        meshCache_.clear();
        cachedBytes_ = 0;
    }

    // Rest-of-M1: per-object velocity overlay for skinned draws
    // (world skin, hands and equipment all use this path; the caller
    // picks the projection pair and the viewport). Re-issues every
    // draw into the caller's velocity target with depth testing.
    // Separate hands can pass their G-buffer bindings to replay PN patches.
    HRESULT recordVelocity(ID3D12Device* device,
        ID3D12GraphicsCommandList* list, FrameArena* arena,
        const float viewProjection[16], const float prevViewProjection[16],
        const level_skin::Stream& stream, bool hud = false,
        const std::vector<level_model_surface::Binding>* handsBindings = nullptr,
        const float* deferredView = nullptr, ModelCache* models = nullptr,
        const float* hudJitterNdc = nullptr)
    {
        if (!stream.active || stream.draws.empty())
            return S_OK;
        if (device == nullptr || list == nullptr || arena == nullptr ||
            viewProjection == nullptr || prevViewProjection == nullptr)
            return E_POINTER;
        if (handsBindings && (!hud || !deferredView || !models ||
            handsBindings->size() != stream.draws.size()))
            return E_INVALIDARG;
        auto& pipeline = hud ? hudVelocityPso_ : velocityPso_;
        ID3D12PipelineState* bound = nullptr;
        std::uint32_t cursor = 0;
        for (const level_skin::Draw& draw : stream.draws)
        {
            const level_model_surface::Binding* binding =
                handsBindings ? &(*handsBindings)[cursor] : nullptr;
            HRESULT hr = S_OK;
            // Neither GA particle shader outputs velocity.
            if (binding && level_model_surface::hudParticle(binding->mode))
            {
                ++cursor;
                continue;
            }
            if (binding && binding->mode == level_model_surface::Mode::HudPN)
            {
                hr = ensurePnVelocity(device);
                if (FAILED(hr))
                    return hr;
                if (bound != pnVelocityPso_.Get())
                {
                    list->SetGraphicsRootSignature(modelRoot_.Get());
                    list->SetPipelineState(pnVelocityPso_.Get());
                    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST);
                    ModelStreamBind streamBind{};
                    hr = beginModelStream(list, kSkinModelRoot, models, streamBind);
                    if (FAILED(hr))
                        return hr;
                    bound = pnVelocityPso_.Get();
                }
                hr = drawOnce(device, list, arena, viewProjection, draw, cursor++,
                    kIdHighBitHands, nullptr, deferredView, models, binding, true,
                    draw.history ? prevViewProjection : viewProjection,
                    draw.history ? hudJitterNdc : nullptr);
                if (FAILED(hr))
                    return hr;
                continue;
            }

            hr = ensureVelocity(device, hud, pipeline);
            if (FAILED(hr))
                return hr;
            if (bound != pipeline.Get())
            {
                list->SetGraphicsRootSignature(velocityRoot_.Get());
                list->SetPipelineState(pipeline.Get());
                list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                bound = pipeline.Get();
            }
            if (!draw.geometry)
                return E_INVALIDARG;
            const std::uint32_t influences = draw.geometry->influences;
            const std::size_t vbCount = draw.geometry->vb.size();
            const std::size_t ibCount = draw.geometry->ib.size();
            const std::size_t boneCount = draw.palette.size();
            if (influences < 1u || influences > 4u || draw.count == 0 ||
                draw.count % 3 != 0 || vbCount == 0 || ibCount == 0 ||
                boneCount == 0 || boneCount > kMaxBones ||
                draw.previousPalette.size() != boneCount ||
                static_cast<std::uint64_t>(draw.first) + draw.count > ibCount)
                return E_INVALIDARG;
            ID3D12Resource* vertexResource = nullptr;
            ID3D12Resource* indexResource = nullptr;
            const std::uint64_t vbBytes =
                static_cast<std::uint64_t>(vbCount) * kVertexBytes;
            const std::uint64_t ibBytes =
                static_cast<std::uint64_t>(ibCount) * sizeof(std::uint16_t);
            hr = findOrUpload(device, draw.mesh, influences,
                draw.geometry->vb.data(), vbBytes,
                draw.geometry->ib.data(), ibBytes,
                &vertexResource, &indexResource);
            if (FAILED(hr))
                return hr;
            level_object_velocity::Constants constants{};
            std::memcpy(constants.vp, viewProjection, sizeof constants.vp);
            std::memcpy(constants.world, draw.world, sizeof constants.world);
            std::memcpy(constants.previous, draw.previous,
                sizeof constants.previous);
            // A HUD draw without history reuses today's pose and camera basis.
            std::memcpy(constants.prevVp,
                hud && !draw.history ? viewProjection : prevViewProjection,
                sizeof constants.prevVp);
            constants.id = cursor;
            // Without history both clips carry the same jitter.
            if (hud && draw.history && hudJitterNdc)
                std::memcpy(constants.pad, hudJitterNdc, 2 * sizeof(float));
            std::memcpy(constants.eyecup, draw.eyecup, sizeof constants.eyecup);
            UploadSlice constantsUpload{};
            hr = arena->constants(&constants, sizeof constants,
                constantsUpload);
            if (FAILED(hr))
                return hr;
            level_skin::Palettes palettes{};
            std::memcpy(palettes.current, draw.palette.data(),
                boneCount * sizeof(level_skin::Bone));
            std::memcpy(palettes.previous, draw.previousPalette.data(),
                boneCount * sizeof(level_skin::Bone));
            UploadSlice paletteUpload{};
            hr = arena->constantsShared(&palettes, sizeof palettes, paletteUpload);
            if (FAILED(hr))
                return hr;
            list->SetGraphicsRootConstantBufferView(0, constantsUpload.gpu);
            list->SetGraphicsRootConstantBufferView(1, paletteUpload.gpu);
            D3D12_VERTEX_BUFFER_VIEW vbView{};
            vbView.BufferLocation = vertexResource->GetGPUVirtualAddress();
            vbView.SizeInBytes = static_cast<UINT>(vbBytes);
            vbView.StrideInBytes = static_cast<UINT>(kVertexBytes);
            list->IASetVertexBuffers(0, 1, &vbView);
            D3D12_INDEX_BUFFER_VIEW ibView{};
            ibView.BufferLocation = indexResource->GetGPUVirtualAddress();
            ibView.SizeInBytes = static_cast<UINT>(ibBytes);
            ibView.Format = DXGI_FORMAT_R16_UINT;
            list->IASetIndexBuffer(&ibView);
            list->DrawIndexedInstanced(draw.count, 1, draw.first, 0, 0);
            ++cursor;
        }
        return S_OK;
    }

    void reset()
    {
        drain();
        pso_ = nullptr;
        root_.Reset();
        vs_.Reset();
        ps_.Reset();
        velocityRoot_.Reset();
        velocityPso_.Reset();
        hudVelocityPso_.Reset();
        pnVelocityPso_.Reset();
        modelRoot_.Reset();
        modelVs_.Reset();
        modelPs_.Reset();
        modelHs_.Reset();
        modelDs_.Reset();
        modelPso_.Reset();
        modelPatchPso_.Reset();
        particleHardPso_.Reset();
        particleAlphaPso_.Reset();
        mode_ = Mode::Unset;
    }

private:
    // Keep the G-buffer raster state, input layout and PN shader math.
    // Only the depth write/test and colour target belong to the overlay.
    HRESULT ensurePnVelocity(ID3D12Device* device)
    {
        if (pnVelocityPso_)
            return S_OK;
        if (!modelRoot_)
            return R5_UNEXPECTED;
        std::string source;
        try
        {
            source = level_skin::pnVelocitySource();
        }
        catch (const std::bad_alloc&)
        {
            return E_OUTOFMEMORY;
        }
        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        const auto compile = [&](const char* entry, const char* profile,
            Microsoft::WRL::ComPtr<ID3DBlob>& code) {
            return r5_shader::compile(source.data(), source.size(), "level_skin_pn_velocity",
                nullptr, nullptr, entry, profile, flags, 0, &code, nullptr);
        };
        Microsoft::WRL::ComPtr<ID3DBlob> vs, hs, ds, ps;
        HRESULT hr = compile("VSDeferred", "vs_5_0", vs);
        if (SUCCEEDED(hr))
            hr = compile(kModelHsEntry, "hs_5_0", hs);
        if (SUCCEEDED(hr))
            hr = compile(kModelDsEntry, "ds_5_0", ds);
        if (SUCCEEDED(hr))
            hr = compile("PSPnVelocity", "ps_5_0", ps);
        if (FAILED(hr))
            return hr;

        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        const ModelInputLayout input = skinModelInputLayout();
        fillModelPipelineDesc(desc, modelRoot_.Get(), vs.Get(), ps.Get(),
            input.elements, input.count);
        fillModelPatchDesc(desc, hs.Get(), ds.Get());
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_EQUAL;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R16G16_FLOAT;
        desc.RTVFormats[1] = DXGI_FORMAT_UNKNOWN;
        desc.RTVFormats[2] = DXGI_FORMAT_UNKNOWN;
        return r5_shader::graphicsPipeline(device, &desc, IID_PPV_ARGS(&pnVelocityPso_));
    }

    // Rest-of-M1: velocity overlay pipeline (own root: two VS CBVs).
    HRESULT ensureVelocity(ID3D12Device* device, bool hud,
        Microsoft::WRL::ComPtr<ID3D12PipelineState>& pipeline)
    {
        if (pipeline)
            return S_OK;
        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        const D3D_SHADER_MACRO hudDefines[] = {{"HUD_VELOCITY", "1"}, {nullptr, nullptr}};
        Microsoft::WRL::ComPtr<ID3DBlob> velocityVs, velocityPs, errors;
        HRESULT hr = r5_shader::compile(level_object_velocity::source,
            sizeof(level_object_velocity::source) - 1,
            "level_object_velocity_shader.h", hud ? hudDefines : nullptr, nullptr, "VSSkin",
            "vs_5_0", flags, 0, &velocityVs, &errors);
        if (FAILED(hr) || !velocityVs)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = r5_shader::compile(level_object_velocity::source,
            sizeof(level_object_velocity::source) - 1,
            "level_object_velocity_shader.h", hud ? hudDefines : nullptr, nullptr, "PSMain",
            "ps_5_0", flags, 0, &velocityPs, &errors);
        if (FAILED(hr) || !velocityPs)
            return FAILED(hr) ? hr : E_FAIL;
        if (!velocityRoot_)
        {
            D3D12_ROOT_PARAMETER params[2]{};
            params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            params[0].Descriptor.ShaderRegister = 0;
            params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL; // HUD PS reads the jitter
            params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            params[1].Descriptor.ShaderRegister = 1;
            params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
            D3D12_ROOT_SIGNATURE_DESC rootDesc{};
            rootDesc.NumParameters = 2;
            rootDesc.pParameters = params;
            rootDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
            Microsoft::WRL::ComPtr<ID3DBlob> rootBlob;
            errors.Reset();
            hr = D3D12SerializeRootSignature(&rootDesc,
                D3D_ROOT_SIGNATURE_VERSION_1, &rootBlob, &errors);
            if (FAILED(hr))
                return hr;
            hr = device->CreateRootSignature(0, rootBlob->GetBufferPointer(),
                rootBlob->GetBufferSize(), IID_PPV_ARGS(&velocityRoot_));
            if (FAILED(hr))
                return hr;
        }
        static const D3D12_INPUT_ELEMENT_DESC input[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "BLENDINDICES", 0, DXGI_FORMAT_R16G16B16A16_UINT, 0, 24,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = velocityRoot_.Get();
        desc.VS.pShaderBytecode = velocityVs->GetBufferPointer();
        desc.VS.BytecodeLength = velocityVs->GetBufferSize();
        desc.PS.pShaderBytecode = velocityPs->GetBufferPointer();
        desc.PS.BytecodeLength = velocityPs->GetBufferSize();
        desc.InputLayout.pInputElementDescs = input;
        desc.InputLayout.NumElements = 4;
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask =
            D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = TRUE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
        // EQUAL: see the rigid velocity PSO (alpha-cutout leaks).
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_EQUAL;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R16G16_FLOAT;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        hr = r5_shader::graphicsPipeline(device, &desc,
            IID_PPV_ARGS(&pipeline));
        return FAILED(hr) ? hr : (pipeline ? S_OK : E_FAIL);
    }

    HRESULT selectHudParticle(ID3D12Device* device, ID3D12GraphicsCommandList* list, bool alphaOnly)
    {
        auto& pipeline = alphaOnly ? particleAlphaPso_ : particleHardPso_;
        if (!pipeline)
        {
            D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
            const ModelInputLayout input = skinModelInputLayout();
            fillModelPipelineDesc(desc, modelRoot_.Get(), modelVs_.Get(),
                modelPs_.Get(), input.elements, input.count);
            desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
            desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
            desc.BlendState.IndependentBlendEnable = TRUE;
            desc.BlendState.RenderTarget[0].RenderTargetWriteMask = 0;
            // particle_alphaonly only supplies R4 target 0 (position).
            if (alphaOnly)
                desc.BlendState.RenderTarget[1].RenderTargetWriteMask = 0;
            auto& blend = desc.BlendState.RenderTarget[2];
            blend.BlendEnable = TRUE;
            blend.SrcBlend = blend.SrcBlendAlpha = D3D12_BLEND_SRC_ALPHA;
            blend.DestBlend = blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
            const HRESULT hr = r5_shader::graphicsPipeline(device, &desc, IID_PPV_ARGS(&pipeline));
            if (FAILED(hr))
                return hr;
        }
        list->SetPipelineState(pipeline.Get());
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        return S_OK;
    }

    HRESULT recordImpl(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        FrameArena* arena, const float viewProjection[16],
        const level_skin::Stream& stream, std::vector<IssuedDraw>& issued,
        std::uint32_t& generation, bool& drew, std::uint32_t idHighBit,
        const float* deferredView, ModelCache* models,
        const std::vector<level_model_surface::Binding>* bindings, bool hands,
        std::uint32_t first = 0, std::uint32_t end = UINT32_MAX)
    {
        if (first == 0)
            issued.clear();
        if (issued.size() != first || first > end || first > stream.draws.size())
            return E_INVALIDARG;
        generation = 0;
        drew = false;
        if (!stream.active)
            return S_OK;
        if (device == nullptr || list == nullptr || arena == nullptr ||
            viewProjection == nullptr)
        {
            return E_POINTER;
        }
        if (stream.generation == 0)
            return E_INVALIDARG;
        if (stream.draws.size() > kMaxDraws)
            return E_INVALIDARG;
        if (stream.draws.empty())
        {
            generation = stream.generation;
            return S_OK;
        }
        const bool deferred = (deferredView != nullptr);
        if (deferred)
        {
            for (unsigned i = 0; i < 16; ++i)
            {
                if (!std::isfinite(deferredView[i]))
                    return E_INVALIDARG;
            }
        }
        if (mode_ == Mode::Unset)
            mode_ = deferred ? Mode::Deferred : Mode::Legacy;
        else if ((mode_ == Mode::Deferred) != deferred)
            return R5_UNEXPECTED;
        if (deferred)
        {
            if (models == nullptr || bindings == nullptr)
                return E_POINTER;
            if (bindings->size() != stream.draws.size())
                return E_INVALIDARG;
        }
        else if (models != nullptr || bindings != nullptr)
        {
            return E_INVALIDARG;
        }
        HRESULT hr = deferred ? ensureModel(device) : ensure(device);
        if (FAILED(hr))
            return hr;
        try
        {
            issued.reserve(stream.draws.size());
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        // One root signature and one heap binding per stream; the
        // PSO/topology follow each draw's PN mode below, changing only
        // when PN and triangle draws alternate.
        bool haveModelPso = false;
        bool useModelPatch = false;
        if (deferred)
        {
            list->SetGraphicsRootSignature(modelRoot_.Get());
            ModelStreamBind streamBind{};
            hr = beginModelStream(list, kSkinModelRoot, models, streamBind);
            if (FAILED(hr))
                return hr;
        }
        else
        {
            list->SetGraphicsRootSignature(root_.Get());
            list->SetPipelineState(pso_.Get());
        }
        // The mesh bucket is draw.mesh: the producer hashed the whole
        // immutable payload and level_skin::validate re-checked it at
        // enqueue, so no second FNV pass over the geometry is needed
        // here. The cache still verifies every lookup with a full
        // payload byte compare, so a hash match can never alias a
        // different payload.
        std::uint32_t cursor = first;
        for (; cursor < end && cursor < stream.draws.size(); ++cursor)
        {
            const auto& draw = stream.draws[cursor];
            if (!draw.geometry)
                return E_INVALIDARG;
            const level_model_surface::Binding* binding =
                deferred ? &(*bindings)[cursor] : nullptr;
            if (deferred)
            {
                if (level_model_surface::hudParticle(binding->mode))
                {
                    if (idHighBit != level_equipment::kIdBase)
                        return E_INVALIDARG;
                    haveModelPso = false;
                    hr = selectHudParticle(device, list,
                        binding->mode == level_model_surface::Mode::HudParticleAlpha);
                }
                else
                    hr = selectModelPso(list,
                        level_model_surface::isPN(binding->mode),
                        modelPso_.Get(), modelPatchPso_.Get(), useModelPatch, haveModelPso);
                if (FAILED(hr))
                    return hr;
            }
            hr = drawOnce(device, list, arena, viewProjection, draw,
                cursor, idHighBit, &issued, deferredView, models, binding,
                hands);
            if (FAILED(hr))
                return hr;
        }
        drew = !issued.empty();
        generation = stream.generation;
        return S_OK;
    }

    struct CachedMesh
    {
        // The producer's payload identity (FNV-1a over influences, vb/ib
        // sizes and the whole payload). Used only as a bucket filter;
        // equality additionally requires influences, sizes and the full
        // payload byte compare below, so identity is payload-exact and
        // never pointer- or hash-only.
        std::uint64_t mesh = 0;
        std::uint32_t influences = 0;
        std::uint64_t vbBytes = 0;
        std::uint64_t ibBytes = 0;
        Microsoft::WRL::ComPtr<ID3D12Resource> vb;
        Microsoft::WRL::ComPtr<ID3D12Resource> ib;
        // CPU-owned immutable comparison bytes: vbBytes of VB followed
        // by ibBytes of IB. Equality is verified against these, never
        // against mapped upload memory (write-combined reads forbidden).
        // This copy is retained memory in addition to the logical
        // VB+IB bytes counted against kMaxCachedBytes.
        std::vector<BYTE> bytes;
    };

    HRESULT findOrUpload(ID3D12Device* device, std::uint64_t mesh,
        std::uint32_t influences, const void* vb, std::uint64_t vbBytes,
        const void* ib, std::uint64_t ibBytes,
        ID3D12Resource** outVb, ID3D12Resource** outIb)
    {
        if (device == nullptr || vb == nullptr || ib == nullptr ||
            outVb == nullptr || outIb == nullptr)
        {
            return E_POINTER;
        }
        *outVb = nullptr;
        *outIb = nullptr;
        for (CachedMesh& entry : meshCache_)
        {
            if (entry.mesh != mesh || entry.influences != influences ||
                entry.vbBytes != vbBytes || entry.ibBytes != ibBytes ||
                entry.bytes.size() != static_cast<std::size_t>(vbBytes + ibBytes))
            {
                continue;
            }
            const BYTE* stored = entry.bytes.data();
            if (std::memcmp(stored, vb, static_cast<std::size_t>(vbBytes)) != 0)
                continue;
            if (std::memcmp(stored + static_cast<std::size_t>(vbBytes),
                    ib, static_cast<std::size_t>(ibBytes)) != 0)
            {
                continue;
            }
            *outVb = entry.vb.Get();
            *outIb = entry.ib.Get();
            return S_OK;
        }
        if (meshCache_.size() >= kMaxCachedMeshes)
            return E_OUTOFMEMORY;
        if (vbBytes > kMaxCachedBytes || ibBytes > kMaxCachedBytes - vbBytes)
            return E_OUTOFMEMORY;
        if (cachedBytes_ > kMaxCachedBytes - vbBytes - ibBytes)
            return E_OUTOFMEMORY;
        Microsoft::WRL::ComPtr<ID3D12Resource> vbResource;
        Microsoft::WRL::ComPtr<ID3D12Resource> ibResource;
        HRESULT hr = createUpload(device, vbBytes, &vbResource);
        if (FAILED(hr))
            return hr;
        hr = createUpload(device, ibBytes, &ibResource);
        if (FAILED(hr))
            return hr;
        // Write-only upload: mapped, filled once, unmapped immediately.
        // The cache never reads mapped memory back; later equality uses
        // the CPU-owned copy stored below.
        const D3D12_RANGE noRead{ 0, 0 };
        void* vbMapped = nullptr;
        hr = vbResource->Map(0, &noRead, &vbMapped);
        if (FAILED(hr))
            return hr;
        std::memcpy(vbMapped, vb, static_cast<std::size_t>(vbBytes));
        vbResource->Unmap(0, nullptr);
        void* ibMapped = nullptr;
        hr = ibResource->Map(0, &noRead, &ibMapped);
        if (FAILED(hr))
            return hr;
        std::memcpy(ibMapped, ib, static_cast<std::size_t>(ibBytes));
        ibResource->Unmap(0, nullptr);
        ID3D12Resource* vbRaw = vbResource.Get();
        ID3D12Resource* ibRaw = ibResource.Get();
        try
        {
            CachedMesh entry;
            entry.mesh = mesh;
            entry.influences = influences;
            entry.vbBytes = vbBytes;
            entry.ibBytes = ibBytes;
            entry.vb = vbResource;
            entry.ib = ibResource;
            entry.bytes.resize(static_cast<std::size_t>(vbBytes + ibBytes));
            std::memcpy(entry.bytes.data(), vb, static_cast<std::size_t>(vbBytes));
            std::memcpy(entry.bytes.data() + static_cast<std::size_t>(vbBytes),
                ib, static_cast<std::size_t>(ibBytes));
            meshCache_.push_back(std::move(entry));
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        cachedBytes_ += vbBytes + ibBytes;
        *outVb = vbRaw;
        *outIb = ibRaw;
        return S_OK;
    }

    static HRESULT createUpload(ID3D12Device* device, std::uint64_t bytes,
        ID3D12Resource** out)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = bytes;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
            &desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(out));
    }

    HRESULT drawOnce(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        FrameArena* arena, const float viewProjection[16],
        const level_skin::Draw& draw, std::uint32_t cursor,
        std::uint32_t idHighBit, std::vector<IssuedDraw>* issued,
        const float* deferredView, ModelCache* models,
        const level_model_surface::Binding* binding, bool hands,
        const float* velocityPreviousVp = nullptr, const float* velocityJitterNdc = nullptr)
    {
        static_assert((kMaxDraws & (kMaxDraws - 1)) == 0,
            "kMaxDraws must be a power of two");
        if (cursor >= kMaxDraws ||
            (idHighBit & static_cast<std::uint32_t>(kMaxDraws - 1)) != 0)
            return E_INVALIDARG;
        const std::uint32_t id = idHighBit | cursor;
        if (!draw.geometry)
            return E_INVALIDARG;
        const std::uint32_t influences = draw.geometry->influences;
        if (influences < 1u || influences > 4u)
            return E_INVALIDARG;
        const std::size_t vbCount = draw.geometry->vb.size();
        const std::size_t ibCount = draw.geometry->ib.size();
        const std::uint32_t count = draw.count;
        const std::uint32_t first = draw.first;
        const std::uint32_t vertices = draw.vertices;
        const std::size_t boneCount = draw.palette.size();
        if (count == 0 || count % 3 != 0)
            return E_INVALIDARG;
        if (vbCount == 0 || vbCount > kMaxVertices)
            return E_INVALIDARG;
        if (ibCount == 0 ||
            ibCount > static_cast<std::size_t>((std::numeric_limits<UINT>::max)()) / 2)
            return E_INVALIDARG;
        if (boneCount == 0 || boneCount > kMaxBones)
            return E_INVALIDARG;
        if (draw.previousPalette.size() != boneCount)
            return E_INVALIDARG;
        const std::uint64_t indexEnd =
            static_cast<std::uint64_t>(first) + count;
        if (indexEnd > ibCount)
            return E_INVALIDARG;
        if (vertices == 0 || vertices > vbCount)
            return E_INVALIDARG;
        ModelDrawBind modelBind{};
        if (binding != nullptr)
        {
            // Deferred model draws validate the binding (per-draw, no
            // rehash, hands pairing per record path) and resolve resident
            // handles before any upload.
            const HRESULT modelHr = resolveModelDraw(models, *binding,
                hands, deferredView, vbCount, modelBind, idHighBit == level_equipment::kIdBase);
            if (FAILED(modelHr))
                return modelHr;
        }
        const std::uint64_t vbBytes =
            static_cast<std::uint64_t>(vbCount) * kVertexBytes;
        const std::uint64_t ibBytes =
            static_cast<std::uint64_t>(ibCount) * sizeof(std::uint16_t);
        if (vbBytes > (std::numeric_limits<UINT>::max)() ||
            ibBytes > (std::numeric_limits<UINT>::max)())
        {
            return E_INVALIDARG;
        }

        ID3D12Resource* vertexResource = nullptr;
        ID3D12Resource* indexResource = nullptr;
        HRESULT hr = findOrUpload(device, draw.mesh, influences,
            draw.geometry->vb.data(), vbBytes,
            draw.geometry->ib.data(), ibBytes, &vertexResource, &indexResource);
        if (FAILED(hr))
            return hr;

        UploadSlice constantsUpload{};
        if (deferredView != nullptr)
        {
            // Deferred b0: legacy words byte-identical, plus the
            // lighting-view rotation columns (column k xyz; w lanes stay
            // zero padding). Row-vector world position/direction times
            // view dots against view columns, matching VSDeferred.
            // Translation is never uploaded: normals ignore it.
            level_skin::DeferredConstants deferredConstants{};
            std::memcpy(deferredConstants.vp, viewProjection,
                sizeof deferredConstants.vp);
            std::memcpy(deferredConstants.world, draw.world,
                sizeof deferredConstants.world);
            std::memcpy(deferredConstants.previous, draw.previous,
                sizeof deferredConstants.previous);
            deferredConstants.id = id;
            std::memcpy(deferredConstants.eyecup, draw.eyecup, sizeof deferredConstants.eyecup);
            deferredConstants.viewRotation[0][0] = deferredView[0];
            deferredConstants.viewRotation[0][1] = deferredView[4];
            deferredConstants.viewRotation[0][2] = deferredView[8];
            deferredConstants.viewRotation[1][0] = deferredView[1];
            deferredConstants.viewRotation[1][1] = deferredView[5];
            deferredConstants.viewRotation[1][2] = deferredView[9];
            deferredConstants.viewRotation[2][0] = deferredView[2];
            deferredConstants.viewRotation[2][1] = deferredView[6];
            deferredConstants.viewRotation[2][2] = deferredView[10];
            if (velocityPreviousVp)
            {
                if (velocityJitterNdc)
                    std::memcpy(deferredConstants.pad, velocityJitterNdc, 2 * sizeof(float));
                level_skin::PnVelocityConstants motionConstants{deferredConstants, {}};
                std::memcpy(motionConstants.previousVp, velocityPreviousVp,
                    sizeof motionConstants.previousVp);
                hr = arena->constants(&motionConstants, sizeof motionConstants, constantsUpload);
            }
            else
                hr = arena->constants(&deferredConstants, sizeof deferredConstants, constantsUpload);
        }
        else
        {
            level_skin::Constants constants{};
            std::memcpy(constants.vp, viewProjection, sizeof constants.vp);
            std::memcpy(constants.world, draw.world, sizeof constants.world);
            std::memcpy(constants.previous, draw.previous,
                sizeof constants.previous);
            constants.id = id;
            hr = arena->constants(&constants, sizeof constants,
                constantsUpload);
        }
        level_skin::Palettes palettes{};
        std::memcpy(palettes.current, draw.palette.data(),
            boneCount * sizeof(level_skin::Bone));
        std::memcpy(palettes.previous, draw.previousPalette.data(),
            boneCount * sizeof(level_skin::Bone));
        if (FAILED(hr))
            return hr;
        UploadSlice paletteUpload{};
        hr = arena->constantsShared(&palettes, sizeof palettes, paletteUpload);
        if (FAILED(hr))
            return hr;

        if (binding != nullptr)
        {
            // Model path: b0, b1 palettes, the 16 b2 DWORDs, the six SRV
            // tables and the slot-1 model vertex buffer alongside slot 0.
            applyModelDraw(list, kSkinModelRoot, modelBind,
                constantsUpload.gpu, paletteUpload.gpu);
        }
        else
        {
            list->SetGraphicsRootConstantBufferView(0, constantsUpload.gpu);
            list->SetGraphicsRootConstantBufferView(1, paletteUpload.gpu);
        }
        D3D12_VERTEX_BUFFER_VIEW vbView{};
        vbView.BufferLocation = vertexResource->GetGPUVirtualAddress();
        vbView.SizeInBytes = static_cast<UINT>(vbBytes);
        vbView.StrideInBytes = static_cast<UINT>(kVertexBytes);
        list->IASetVertexBuffers(0, 1, &vbView);
        D3D12_INDEX_BUFFER_VIEW ibView{};
        ibView.BufferLocation = indexResource->GetGPUVirtualAddress();
        ibView.SizeInBytes = static_cast<UINT>(ibBytes);
        ibView.Format = DXGI_FORMAT_R16_UINT;
        list->IASetIndexBuffer(&ibView);
        list->DrawIndexedInstanced(count, 1, first, 0, 0);

        if (!issued)
            return S_OK;
        IssuedDraw record{};
        record.object = draw.object;
        record.lifetime = draw.lifetime;
        record.model = draw.model;
        record.child = draw.child;
        record.mesh = draw.mesh;
        record.first = first;
        record.count = count;
        record.vertices = vertices;
        record.influences = influences;
        record.boneCount = static_cast<std::uint32_t>(boneCount);
        record.history = draw.history ? true : false;
        std::memcpy(record.world, draw.world, sizeof record.world);
        std::memcpy(record.previous, draw.previous, sizeof record.previous);
        std::memcpy(record.palette, draw.palette.data(),
            boneCount * sizeof(level_skin::Bone));
        std::memcpy(record.previousPalette, draw.previousPalette.data(),
            boneCount * sizeof(level_skin::Bone));
        try
        {
            issued->push_back(record);
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        return S_OK;
    }

    // Legacy two-target pipeline: compiles level_skin::source alone
    // (VSMain/PSMain, strictness + O3) with its own two-CBV root signature
    // and single PSO. Deferred records never reach here; they use
    // ensureModel() with their own root signature and PSO instead.
    HRESULT ensure(ID3D12Device* device)
    {
        if (root_ && pso_)
            return S_OK;
        if (device == nullptr)
            return E_POINTER;
        if (mode_ != Mode::Legacy)
            return R5_UNEXPECTED;
        constexpr UINT flags =
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = r5_shader::compile(level_skin::source,
            sizeof(level_skin::source) - 1, "level_skin_shader.h",
            nullptr, nullptr, "VSMain", "vs_5_0", flags, 0, &vs_,
            &errors);
        if (FAILED(hr) || !vs_ || vs_->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        errors.Reset();
        hr = r5_shader::compile(level_skin::source,
            sizeof(level_skin::source) - 1, "level_skin_shader.h",
            nullptr, nullptr, "PSMain", "ps_5_0", flags, 0, &ps_,
            &errors);
        if (FAILED(hr) || !ps_ || ps_->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;

        const UINT b0Bytes =
            static_cast<UINT>(sizeof(level_skin::Constants));
        ShaderInfo vsInfo{};
        hr = reflectShader(vs_->GetBufferPointer(), vs_->GetBufferSize(),
            static_cast<UINT>(ShaderStage::Vertex), vsInfo);
        if (FAILED(hr))
            return hr;
        const std::vector<ShaderBinding> vsBindings = {
            { "LevelSkinConstants", D3D_SIT_CBUFFER, 0, 1, 0, b0Bytes },
            { "LevelSkinPalettes", D3D_SIT_CBUFFER, 1, 1, 0,
                static_cast<UINT>(sizeof(level_skin::Palettes)) },
        };
        hr = validateBindings(vsInfo, vsBindings);
        if (FAILED(hr))
            return hr;
        ShaderInfo psInfo{};
        hr = reflectShader(ps_->GetBufferPointer(), ps_->GetBufferSize(),
            static_cast<UINT>(ShaderStage::Pixel), psInfo);
        if (FAILED(hr))
            return hr;
        const std::vector<ShaderBinding> psBindings = {
            { "LevelSkinConstants", D3D_SIT_CBUFFER, 0, 1, 0, b0Bytes },
        };
        hr = validateBindings(psInfo, psBindings);
        if (FAILED(hr))
            return hr;

        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[0].Descriptor.ShaderRegister = 0;
        params[0].Descriptor.RegisterSpace = 0;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[1].Descriptor.ShaderRegister = 1;
        params[1].Descriptor.RegisterSpace = 0;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        D3D12_ROOT_SIGNATURE_DESC rsDesc{};
        rsDesc.NumParameters = 2;
        rsDesc.pParameters = params;
        rsDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
                       D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
                       D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
                       D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;
        Microsoft::WRL::ComPtr<ID3DBlob> serialized;
        Microsoft::WRL::ComPtr<ID3DBlob> serializeErrors;
        hr = D3D12SerializeRootSignature(&rsDesc, D3D_ROOT_SIGNATURE_VERSION_1,
            &serialized, &serializeErrors);
        if (FAILED(hr) || !serialized || serialized->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        hr = device->CreateRootSignature(0, serialized->GetBufferPointer(),
            serialized->GetBufferSize(), IID_PPV_ARGS(&root_));
        if (FAILED(hr) || !root_)
        {
            const HRESULT removed = device->GetDeviceRemovedReason();
            return FAILED(removed) ? removed : (FAILED(hr) ? hr : E_FAIL);
        }

        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        fillPipelineDesc(desc);
        hr = r5_shader::graphicsPipeline(device, &desc, IID_PPV_ARGS(&pso_));
        if (FAILED(hr) || !pso_)
        {
            root_.Reset();
            const HRESULT removed = device->GetDeviceRemovedReason();
            return FAILED(removed) ? removed : (FAILED(hr) ? hr : E_FAIL);
        }
        return S_OK;
    }

    // N7 M1 deferred-model pipeline: compiles the shared model variant
    // (Worker C sources, VSDeferred/PSDeferred, strictness + O3, CPU
    // reflection validated), builds the model root signature (b0, skin
    // b1, b2, six SRV tables, sampler table, trailing b3 PN constants
    // with hull/domain access) and creates the dedicated triangle PSO
    // with the slot-1 model input elements, plus its PATCH twin (same
    // VS/PS, states and buffers, strict O3 HSModel/DSModel pair). The
    // mesh cache, receipt and lifetime discipline stay exactly as in
    // the legacy path.
    HRESULT ensureModel(ID3D12Device* device)
    {
        if (modelRoot_ && modelPso_ && modelPatchPso_ && modelHs_ && modelDs_)
            return S_OK;
        if (device == nullptr)
            return E_POINTER;
        if (mode_ != Mode::Deferred)
            return R5_UNEXPECTED;
        HRESULT hr = compileModelVariant(level_skin::deferredSource,
            "level_skin_deferred_model", "LevelSkinConstants",
            static_cast<UINT>(sizeof(level_skin::DeferredConstants)),
            true, modelVs_, modelPs_);
        if (FAILED(hr))
            return hr;
        hr = compileModelPatchStages(level_skin::deferredSource,
            "level_skin_deferred_model", modelHs_, modelDs_);
        if (FAILED(hr))
            return hr;
        hr = createModelRootSignature(device, kSkinModelRoot, &modelRoot_);
        if (FAILED(hr))
            return hr;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        const ModelInputLayout modelInput = skinModelInputLayout();
        fillModelPipelineDesc(desc, modelRoot_.Get(), modelVs_.Get(),
            modelPs_.Get(), modelInput.elements, modelInput.count);
        hr = r5_shader::graphicsPipeline(device,
            &desc, IID_PPV_ARGS(&modelPso_));
        if (FAILED(hr) || !modelPso_)
        {
            modelRoot_.Reset();
            const HRESULT removed = device->GetDeviceRemovedReason();
            return FAILED(removed) ? removed : (FAILED(hr) ? hr : E_FAIL);
        }
        D3D12_GRAPHICS_PIPELINE_STATE_DESC patchDesc = desc;
        fillModelPatchDesc(patchDesc, modelHs_.Get(), modelDs_.Get());
        hr = r5_shader::graphicsPipeline(device,
            &patchDesc, IID_PPV_ARGS(&modelPatchPso_));
        if (FAILED(hr) || !modelPatchPso_)
        {
            modelPso_.Reset();
            modelRoot_.Reset();
            const HRESULT removed = device->GetDeviceRemovedReason();
            return FAILED(removed) ? removed : (FAILED(hr) ? hr : E_FAIL);
        }
        return S_OK;
    }

    // Same MRT/depth/rasterizer contract as the rigid diagnostic pass,
    // plus the skinning inputs: id R32_UINT, color RGBA8, D32_FLOAT depth
    // LESS-write, one viewport/scissor, solid fill, no culling. Deferred
    // mode appends the PackPosition RGBA16F plane as the third target;
    // everything else is identical.
    void fillPipelineDesc(D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc) const
    {
        static const D3D12_INPUT_ELEMENT_DESC input[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "BLENDINDICES", 0, DXGI_FORMAT_R16G16B16A16_UINT, 0, 24,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        desc.pRootSignature = root_.Get();
        desc.VS.pShaderBytecode = vs_->GetBufferPointer();
        desc.VS.BytecodeLength = vs_->GetBufferSize();
        desc.PS.pShaderBytecode = ps_->GetBufferPointer();
        desc.PS.BytecodeLength = ps_->GetBufferSize();
        desc.InputLayout.pInputElementDescs = input;
        desc.InputLayout.NumElements = 4;
        desc.BlendState.IndependentBlendEnable = FALSE;
        for (auto& target : desc.BlendState.RenderTarget)
        {
            target.SrcBlend = D3D12_BLEND_ONE;
            target.DestBlend = D3D12_BLEND_ZERO;
            target.BlendOp = D3D12_BLEND_OP_ADD;
            target.SrcBlendAlpha = D3D12_BLEND_ONE;
            target.DestBlendAlpha = D3D12_BLEND_ZERO;
            target.BlendOpAlpha = D3D12_BLEND_OP_ADD;
            target.LogicOp = D3D12_LOGIC_OP_NOOP;
            target.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        }
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = r5::sceneCullMode();
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.DepthStencilState.DepthEnable = TRUE;
        desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
        desc.DepthStencilState.StencilReadMask = D3D12_DEFAULT_STENCIL_READ_MASK;
        desc.DepthStencilState.StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK;
        for (D3D12_DEPTH_STENCILOP_DESC* face : {
                &desc.DepthStencilState.FrontFace, &desc.DepthStencilState.BackFace })
        {
            face->StencilFailOp = D3D12_STENCIL_OP_KEEP;
            face->StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
            face->StencilPassOp = D3D12_STENCIL_OP_KEEP;
            face->StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        }
        desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 2;
        desc.RTVFormats[0] = DXGI_FORMAT_R32_UINT;
        desc.RTVFormats[1] = liveColorFormat();
        if (mode_ == Mode::Deferred)
        {
            desc.NumRenderTargets = 3;
            desc.RTVFormats[2] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        }
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
    }

    static void appendLe32(std::string& bytes, std::uint32_t value)
    {
        for (unsigned shift = 0; shift < 32; shift += 8)
            bytes.push_back(static_cast<char>((value >> shift) & 0xffu));
    }

    static void appendLe64(std::string& bytes, std::uint64_t value)
    {
        appendLe32(bytes, static_cast<std::uint32_t>(value & 0xffffffffull));
        appendLe32(bytes, static_cast<std::uint32_t>((value >> 32) & 0xffffffffull));
    }

    static void appendBits(std::string& bytes, float value)
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof bits);
        appendLe32(bytes, bits);
    }

    Mode mode_ = Mode::Unset;
    std::vector<CachedMesh> meshCache_;
    std::uint64_t cachedBytes_ = 0;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3DBlob> vs_;
    Microsoft::WRL::ComPtr<ID3DBlob> ps_;
    // Rest-of-M1 velocity overlay state.
    Microsoft::WRL::ComPtr<ID3D12RootSignature> velocityRoot_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> velocityPso_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> hudVelocityPso_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pnVelocityPso_;
    // Owning: CreateGraphicsPipelineState returns a reference. A raw view
    // here leaked it at reset().
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_;
    // N7 M1 deferred-model state: its own root signature and PSO (b0,
    // skin b1, b2, six SRV tables, sampler table). Released by reset();
    // call after GPU idle, like the mesh cache drain.
    Microsoft::WRL::ComPtr<ID3D12RootSignature> modelRoot_;
    Microsoft::WRL::ComPtr<ID3DBlob> modelVs_;
    Microsoft::WRL::ComPtr<ID3DBlob> modelPs_;
    Microsoft::WRL::ComPtr<ID3DBlob> modelHs_;
    Microsoft::WRL::ComPtr<ID3DBlob> modelDs_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> modelPso_;
    // N7 M1 PN patch twin: same VS/PS, states and buffers as modelPso_,
    // PATCH topology with the HSModel/DSModel pair. Selected per draw on
    // isPN (world and hands alike); released with the triangle PSO above.
    // Both are owning (CreateGraphicsPipelineState), like the legacy PSO.
    Microsoft::WRL::ComPtr<ID3D12PipelineState> modelPatchPso_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> particleHardPso_, particleAlphaPso_;
};

} // namespace r5::native
