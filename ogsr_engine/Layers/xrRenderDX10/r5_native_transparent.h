#pragma once

// r5_native_transparent.h — N7 M4 native transparent sorted/glass pass.
//
// Standalone header-only unit. Only the Windows SDK, WRL, the C++ standard
// library, the level_transparent contract, the landed TransparentPipeline,
// the resident ModelCache, the shared ShadowModels mesh cache, the
// TransparentCache, the level texture/catalog tables and ForwardPass (for its
// shared b0 forward-word builder) are used. C++20, NOMINMAX, namespace
// r5::native. CPU-recorded D3D12 work only: no submits, no waits, no D3D11,
// no readbacks; no exceptions escape; no global state.
//
// One TransparentPass owns one TransparentPipeline, prepared lazily on the
// first begin() and released by reset() while the queue is idle. It owns no
// targets and no mesh or image resources: meshes come from the caller's
// ShadowModels (same device and stream.generation pin, no cache copy), base
// images from the ModelCache, normal sets and environment cubes from the
// TransparentCache, level geometry from levelLookup and lightmap/hemi/base
// texture slots from textureLookup.
//
// begin() prepares one active view from the explicitly passed stream (the
// View carries no transparent stream; the caller validates the gates and
// this still checks the stream with level_transparent::validate(..., false)).
// Every draw is preflighted before any heap write: resident mesh views, level
// ranges, base/cube resources and per-draw b0 words plus one zero-padded
// 6144-byte palette per one-bone draw. No heap writes happen after GPU issue
// because begin() writes every SRV and every upload byte up front and
// issueBefore() only binds.
//
// Target is per retired frame slot and view only: default constructible,
// nothrow movable, never copied. It owns a shader-visible SRV heap (grow-only,
// four contiguous entries per staged draw: t0 base, t1 hemi, t2 lightmap,
// t3 environment cube) and one reusable UPLOAD buffer holding the
// 256-aligned b0 blocks (336 bytes each, 512 stride) plus one 6144-byte
// zero-padded palette per one-bone draw only (compact: rigid draws reserve
// no palette space; no arena is used). It also owns the staged draw views
// and the sampled receipt. Target::reset() releases everything; count()
// reports the owned GPU resource count (heap plus upload buffer);
// invalidate() clears stale output only (receipt, cursors and phase-done
// flags, keeping staged draws and GPU resources); issued() reads the sampled
// receipt (empty when unsampled); complete() reads true once both phase
// flushes landed, including empty phases.
//
// issueBefore() issues one phase slice against the caller's RTV/DSV,
// viewport and scissor. Phase 2 consumes the sorted list first, then phase 3
// the glass (distort) list; a phase-3 call before the phase-2 flush reports
// E_UNEXPECTED. Each call consumes every staged mesh whose ordinal is below
// the given next particle ordinal and stops: an equal ordinal reports
// E_INVALIDARG (mesh/particle overlap); UINT_MAX flushes the rest of the
// phase and ends it. Particle ordinals below 65536 are all accepted; anything
// else but the sentinel reports E_INVALIDARG. Zero meshes are legal: an
// empty phase still needs its UINT_MAX flush before complete() reads true.
// Every issuing call rebinds pipeline, root signature, heaps, descriptor
// tables, input assembly, viewport/scissor and RTV/DSV; all resources are
// already in the states begin() left them in. No particle calls are made
// here; the caller interleaves them by ordinal.
//
// Sampled only: after each real DrawIndexedInstanced exactly 10 words are
// appended: the phase (2 sorted, 3 glass) then the nine evidence fields from
// docs/renderer/evidence/2026-12-15-n7-transparent-inputs.json in order —
// ordinal, family, type, influences, childOrVisual, firstIndex, indexCount,
// vertices and the float-bits lod. Only families 1..6 exist here. For model
// draws type/childOrVisual/firstIndex/indexCount/vertices come from the
// shadow-model draw (type, child, mesh-relative first, count, vertices);
// for Lightmap draws they come from the wallmark draw and its catalog entry
// (catalog.findVisual(visual)->type, visual, absolute firstIndex,
// indexCount, vertexCount); lod is always the outer draw word. issued is
// cleared by begin() and on every failure, and stays empty when unsampled.
//
// Per draw:
// * b0 (336 bytes) is level_transparent_shader::Constants: the forward words
//   through ForwardPass::buildConstants, the draw world (identity for
//   Lightmap), view.lighting.view, eyeTime (view.wallmarks.eye plus
//   view.weather.time) and material (hemi, sun, stream.affects, 0);
// * skinned draws (one bone) bind one palette CBV from the upload buffer,
//   zero-padded to 6144 bytes like the emissive pass; rigid draws never
//   bind b1;
// * input assembly is the mesh VBV/IBV pair from ShadowModels::meshViews
//   plus the 12-byte-stride normal set from TransparentCache::lookup, except
//   Lightmap which binds the single 32-byte-stride level VB from
//   levelLookup like r5_native_forward.h;
// * t0 is the ModelCache image resource for model draws (explicit all-mip
//   2D SRV) and textureLookup(level.image) for Lightmap; t1/t2 are
//   textureLookup(hemiImage/lightImage) for Lightmap and typed null 2D SRVs
//   elsewhere; t3 is the per-draw TransparentCache cube (all mips) for
//   Environment, the environment0 cube (all mips) for Lightmap and a typed
//   null cube SRV elsewhere; the sampler table is the real level s0 heap
//   start, s1/s2 stay static in the root signature.
//
// Failure model: null device/list pointers report E_POINTER; an inactive or
// invalid stream, a bad phase, a non-sentinel ordinal at or above 65536, a
// zero viewport/scissor or a missing RTV/DSV report E_INVALIDARG; an equal
// mesh/particle ordinal reports E_INVALIDARG; a phase-3 call before the
// phase-2 flush, an unprepared target, a pipeline on another device or a
// missing resident asset report E_UNEXPECTED; arena-free allocation
// exhaustion reports E_OUTOFMEMORY or propagates.
//
// No CPU view or stream references are retained across begin(): only values
// (matrices, ordinals, GPU addresses, view structs) are staged.
//
// Author: Muse Spark 1.3 (Meta MSL, T3 Code)

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <utility>
#include <vector>

#include "../../Include/level_catalog.h"
#include "../../Include/level_skin.h"
#include "../../Include/level_texture.h"
#include "../../Include/level_transparent.h"
#include "../../Include/level_view.h"
#include "r5_native_forward.h"
#include "r5_native_level.h"
#include "r5_native_models.h"
#include "r5_native_shadow_models.h"
#include "r5_native_textures.h"
#include "r5_native_transparent_cache.h"
#include "r5_native_transparent_pipeline.h"

#include "r5_native_fail.h"

namespace r5::native
{
// The 3D PDA screen texture (r5_device.cpp owns it; PIXEL_SHADER_RESOURCE).
inline ID3D12Resource* pdaScreen = nullptr;

class TransparentPass
{
public:
    D3D12_CPU_DESCRIPTOR_HANDLE thermalRtv{};
    // Appended words per sampled draw: phase plus the nine evidence fields.
    static constexpr std::uint32_t kReceiptWords = 10;
    // Sorted phase then glass (distort) phase, matching the evidence routes.
    static constexpr UINT kPhaseSorted = 2;
    static constexpr UINT kPhaseGlass = 3;
    // Receipt word of the HUD slice that ends the sorted phase (M3 S8).
    static constexpr UINT kPhaseHudSorted = 4;
    // Priority-1 meshes, interleaved with the additive particles (M3 S9).
    static constexpr UINT kPhasePriority = 1;
    // Sentinel that flushes the rest of a phase and ends it.
    static constexpr UINT kFlushAll = (std::numeric_limits<UINT>::max)();
    // Particle ordinals below this are accepted alongside the sentinel.
    static constexpr UINT kMaxParticleOrdinal = 65536;
    // Four contiguous SRV entries per staged draw: t0, t1, t2, t3.
    static constexpr UINT kSrvPerDraw = 4;
    // b0 upload block: 416 bytes rounded up to the 256 CBV alignment.
    static constexpr UINT64 kB0BlockBytes = 512;
    static_assert(sizeof(level_transparent_shader::Constants) == 416,
        "transparent b0 must stay 416 bytes");

    class Target
    {
    public:
        Target() = default;
        Target(const Target&) = delete;
        Target& operator=(const Target&) = delete;
        Target(Target&&) noexcept = default;
        Target& operator=(Target&&) noexcept = default;
        ~Target() = default;

        // Releases the heap, the upload buffer and all staged state. Call
        // only while the queue is idle for this instance. Idempotent.
        void reset() noexcept
        {
            releaseResources();
            staged_.clear();
            issued_.clear();
            device_ = nullptr;
            prepared_ = false;
            sampled_ = false;
            priorityEnd_ = 0;
            cursorPriority_ = 0;
            sortedEnd_ = 0;
            cursorSorted_ = 0;
            cursorGlass_ = 0;
            sortedDone_ = false;
            glassDone_ = false;
        }

        // Clears stale output only: the receipt, both cursors and both
        // phase-done flags. Staged draws and GPU resources are kept.
        void invalidate() noexcept
        {
            issued_.clear();
            cursorPriority_ = 0;
            cursorSorted_ = priorityEnd_;
            cursorGlass_ = sortedEnd_;
            sortedDone_ = false;
            glassDone_ = false;
        }

        // Owned GPU resources: the SRV heap plus the upload buffer.
        UINT64 count() const noexcept
        {
            return (heap_ ? 1ull : 0ull) + (upload_ ? 1ull : 0ull);
        }

        const std::vector<std::uint32_t>& issued() const noexcept
        {
            return issued_;
        }

        // True once both phase flushes landed, including empty phases.
        bool complete() const noexcept
        {
            return prepared_ && sortedDone_ && glassDone_;
        }

    private:
        friend class TransparentPass;

        struct Staged
        {
            std::uint32_t ordinal = 0;
            UINT family = 0;
            std::uint32_t type = 0;
            UINT influences = 0;
            std::uint32_t childOrVisual = 0;
            UINT first = 0;
            UINT count = 0;
            INT baseVertex = 0;
            UINT vertices = 0;
            std::uint32_t lodBits = 0;
            D3D12_VERTEX_BUFFER_VIEW vb0{};
            D3D12_INDEX_BUFFER_VIEW ib{};
            D3D12_VERTEX_BUFFER_VIEW vb1{};
            bool twoSlots = false;
            bool hud = false; // ordinal is biased by kMaxParticleOrdinal
            D3D12_GPU_VIRTUAL_ADDRESS b0 = 0;
            D3D12_GPU_VIRTUAL_ADDRESS palette = 0;
            D3D12_GPU_DESCRIPTOR_HANDLE srv{};
        };

        void releaseResources() noexcept
        {
            if (upload_ && uploadCpu_ != nullptr)
            {
                upload_->Unmap(0, nullptr);
                uploadCpu_ = nullptr;
            }
            upload_.Reset();
            uploadGpu_ = 0;
            uploadSize_ = 0;
            heap_.Reset();
            heapCapacity_ = 0;
            heapStride_ = 0;
        }

        std::vector<Staged> staged_;
        std::vector<std::uint32_t> issued_;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
        Microsoft::WRL::ComPtr<ID3D12Resource> upload_;
        void* uploadCpu_ = nullptr;
        D3D12_GPU_VIRTUAL_ADDRESS uploadGpu_ = 0;
        UINT64 uploadSize_ = 0;
        ID3D12Device* device_ = nullptr; // creating device; non-owned
        UINT heapCapacity_ = 0; // descriptors currently committed
        UINT heapStride_ = 0;
        std::size_t priorityEnd_ = 0; // staged size where sorted begins
        std::size_t cursorPriority_ = 0;
        std::size_t sortedEnd_ = 0; // staged size where glass begins
        bool prepared_ = false;
        bool sampled_ = false;
        std::size_t cursorSorted_ = 0;
        std::size_t cursorGlass_ = 0;
        bool sortedDone_ = false;
        bool glassDone_ = false;
    };

    TransparentPass() = default;
    TransparentPass(const TransparentPass&) = delete;
    TransparentPass& operator=(const TransparentPass&) = delete;
    TransparentPass(TransparentPass&&) noexcept = default;
    TransparentPass& operator=(TransparentPass&&) noexcept = default;
    ~TransparentPass() = default;

    // Releases the owned pipeline. Call only while the queue is idle for
    // this instance. Idempotent.
    void reset() noexcept
    {
        pipeline_.reset();
    }

    // Prepares one active view: preflights every draw, grows the target heap
    // and upload buffer as needed, then writes all four SRVs plus every b0
    // and palette byte up front. Records no commands and binds nothing.
    HRESULT begin(ID3D12Device* device, const level_view::View& view,
        const level_transparent::Stream& stream, const ModelCache& models,
        ShadowModels& meshes, const TransparentCache& cache,
        ID3D12Resource* environment0, Target& target,
        bool sampled) noexcept
    {
        try
        {
            return stage(device, view, stream, models, meshes, cache,
                environment0, target, sampled);
        }
        catch (const std::bad_alloc&)
        {
            target.issued_.clear();
            return E_OUTOFMEMORY;
        }
        catch (...)
        {
            target.issued_.clear();
            return E_FAIL;
        }
    }

    // Issues one phase slice: every staged mesh of the phase whose ordinal
    // is below the given next particle ordinal. Rebinds pipeline, root,
    // heaps, descriptors, input assembly, viewport/scissor and RTV/DSV.
    HRESULT issueBefore(ID3D12GraphicsCommandList* list, Target& target,
        UINT phase, UINT ordinal, D3D12_CPU_DESCRIPTOR_HANDLE rtv,
        D3D12_CPU_DESCRIPTOR_HANDLE dsv, const D3D12_VIEWPORT& viewport,
        const D3D12_RECT& scissor) noexcept
    {
        try
        {
            return issue(list, target, phase, ordinal, rtv, dsv, viewport,
                scissor);
        }
        catch (const std::bad_alloc&)
        {
            target.issued_.clear();
            return E_OUTOFMEMORY;
        }
        catch (...)
        {
            target.issued_.clear();
            return E_FAIL;
        }
    }

private:
    struct PreparedDraw
    {
        const level_transparent::Draw* draw = nullptr;
        UINT family = 0;
        UINT influences = 0;
        bool lightmap = false;
        std::uint32_t receiptType = 0; // lightmap catalog visual type
        D3D12_VERTEX_BUFFER_VIEW vb0{};
        D3D12_INDEX_BUFFER_VIEW ib{};
        D3D12_VERTEX_BUFFER_VIEW vb1{};
        ID3D12Resource* base = nullptr; // borrowed; never stored
        ID3D12Resource* cube = nullptr; // borrowed; never stored
        ID3D12Resource* hemi = nullptr; // borrowed; never stored
        ID3D12Resource* light = nullptr; // borrowed; never stored
        DXGI_FORMAT baseFormat = DXGI_FORMAT_UNKNOWN;
        UINT baseMips = 0;
        DXGI_FORMAT cubeFormat = DXGI_FORMAT_UNKNOWN;
        UINT cubeMips = 0;
        DXGI_FORMAT hemiFormat = DXGI_FORMAT_UNKNOWN;
        UINT hemiMips = 0;
        DXGI_FORMAT lightFormat = DXGI_FORMAT_UNKNOWN;
        UINT lightMips = 0;
    };

    static std::uint32_t bitsOf(float value) noexcept
    {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        return bits;
    }

    static bool finite16(const float* values) noexcept
    {
        if (values == nullptr)
            return false;
        for (int i = 0; i < 16; ++i)
        {
            if (!std::isfinite(values[i]))
                return false;
        }
        return true;
    }

    static bool finite3(const float* values) noexcept
    {
        if (values == nullptr)
            return false;
        return std::isfinite(values[0]) && std::isfinite(values[1]) &&
            std::isfinite(values[2]);
    }

    static void identity(float (&world)[16]) noexcept
    {
        world[0] = 1.0f;
        world[1] = 0.0f;
        world[2] = 0.0f;
        world[3] = 0.0f;
        world[4] = 0.0f;
        world[5] = 1.0f;
        world[6] = 0.0f;
        world[7] = 0.0f;
        world[8] = 0.0f;
        world[9] = 0.0f;
        world[10] = 1.0f;
        world[11] = 0.0f;
        world[12] = 0.0f;
        world[13] = 0.0f;
        world[14] = 0.0f;
        world[15] = 1.0f;
    }

    HRESULT stage(ID3D12Device* device, const level_view::View& view,
        const level_transparent::Stream& stream, const ModelCache& models,
        ShadowModels& meshes, const TransparentCache& cache,
        ID3D12Resource* environment0, Target& target, bool sampled)
    {
        if (device == nullptr)
            return E_POINTER;
        target.issued_.clear();
        if (!stream.active)
            return E_INVALIDARG;
        if (!level_transparent::validate(stream, view.viewProjection,
                level_catalog::instance(), level_texture::instance(), false))
        {
            return E_INVALIDARG;
        }
        if (target.device_ != nullptr && target.device_ != device)
        {
            target.releaseResources();
            target.prepared_ = false;
            return R5_UNEXPECTED;
        }

        level_forward_shader::Constants forwardWords{};
        if (!ForwardPass::buildConstants(view, forwardWords))
            return E_INVALIDARG;
        if (!finite16(view.lighting.view) || !finite3(view.wallmarks.eye) ||
            !std::isfinite(view.weather.time))
        {
            return E_INVALIDARG;
        }

        HRESULT hr = pipeline_.prepare(device);
        if (FAILED(hr))
            return hr;
        if (pipeline_.root() == nullptr)
            return R5_UNEXPECTED;

        const std::size_t priorityCount = stream.priority.size();
        const std::size_t sortedCount = stream.sorted.size();
        const std::size_t hudCount = stream.hud.size();
        const std::size_t glassCount = stream.distort.size();
        const std::size_t total = priorityCount + sortedCount + hudCount + glassCount;

        std::vector<PreparedDraw> prepared;
        prepared.reserve(total);
        std::size_t skinned = 0;
        bool needsEnvironment = false;
        for (std::size_t i = 0; i < priorityCount; ++i)
        {
            hr = preflight(device, stream, stream.priority[i], models, meshes,
                cache, prepared, skinned, needsEnvironment);
            if (FAILED(hr))
                return hr;
        }
        for (std::size_t i = 0; i < sortedCount; ++i)
        {
            hr = preflight(device, stream, stream.sorted[i], models, meshes,
                cache, prepared, skinned, needsEnvironment);
            if (FAILED(hr))
                return hr;
        }
        for (std::size_t i = 0; i < hudCount; ++i)
        {
            hr = preflight(device, stream, stream.hud[i], models, meshes,
                cache, prepared, skinned, needsEnvironment);
            if (FAILED(hr))
                return hr;
        }
        for (std::size_t i = 0; i < glassCount; ++i)
        {
            hr = preflight(device, stream, stream.distort[i], models, meshes,
                cache, prepared, skinned, needsEnvironment);
            if (FAILED(hr))
                return hr;
        }

        if (needsEnvironment)
        {
            if (environment0 == nullptr)
                return E_POINTER;
            if (!validCube(environment0))
                return E_INVALIDARG;
        }

        hr = ensureHeap(device, target, total);
        if (FAILED(hr))
            return hr;
        hr = ensureUpload(device, target, total, skinned);
        if (FAILED(hr))
            return hr;

        // Every offset is validated before the first descriptor or byte is
        // written; no heap write can run past the committed capacity.
        std::vector<Target::Staged> staged;
        staged.reserve(total);
        BYTE* bytes =
            static_cast<BYTE*>(target.uploadCpu_); // null when total == 0
        const UINT64 paletteBase = static_cast<UINT64>(total) * kB0BlockBytes;
        std::size_t paletteIndex = 0;
        for (std::size_t i = 0; i < total; ++i)
        {
            const PreparedDraw& p = prepared[i];
            const level_transparent::Draw& d = *p.draw;

            const UINT64 slot = static_cast<UINT64>(i) *
                static_cast<UINT64>(kSrvPerDraw);
            if (slot + static_cast<UINT64>(kSrvPerDraw) >
                static_cast<UINT64>(target.heapCapacity_))
            {
                return R5_UNEXPECTED;
            }
            D3D12_CPU_DESCRIPTOR_HANDLE cpu =
                target.heap_->GetCPUDescriptorHandleForHeapStart();
            cpu.ptr += static_cast<SIZE_T>(
                static_cast<UINT64>(target.heapStride_) * slot);
            D3D12_GPU_DESCRIPTOR_HANDLE gpu =
                target.heap_->GetGPUDescriptorHandleForHeapStart();
            gpu.ptr += static_cast<UINT64>(target.heapStride_) * slot;

            const UINT64 b0Offset =
                static_cast<UINT64>(i) * kB0BlockBytes;
            if (bytes == nullptr ||
                b0Offset + sizeof(level_transparent_shader::Constants) >
                    target.uploadSize_)
            {
                return R5_UNEXPECTED;
            }
            level_transparent_shader::Constants constants{};
            constants.forward = forwardWords;
            const bool hud = i >= priorityCount + sortedCount &&
                i < priorityCount + sortedCount + hudCount;
            if (p.lightmap)
                identity(constants.world);
            else
                std::memcpy(constants.world, d.model.world,
                    sizeof(constants.world));
            std::memcpy(constants.view, view.lighting.view,
                sizeof(constants.view));
            if (hud)
            {
                // R4 CHUDTransformHelper replaces the camera matrices only;
                // eye_position and fog stay the world camera's.
                static_assert(sizeof(constants.forward.viewProjection) ==
                    sizeof(stream.hudViewProjection));
                std::memcpy(constants.forward.viewProjection,
                    stream.hudViewProjection,
                    sizeof(constants.forward.viewProjection));
                std::memcpy(constants.view, stream.hudView,
                    sizeof(constants.view));
            }
            constants.eyeTime[0] = view.wallmarks.eye[0];
            constants.eyeTime[1] = view.wallmarks.eye[1];
            constants.eyeTime[2] = view.wallmarks.eye[2];
            constants.eyeTime[3] = view.weather.time;
            constants.material[0] = d.hemi;
            // DistortColour does not use sun lighting. Its mask has a
            // separate, ordinary model_distort vertex shader.
            constants.material[1] = d.inverseFade ? 1.f : d.sun;
            constants.material[2] = stream.affects;
            constants.material[3] = d.fadeScale;
            std::memcpy(constants.actorParams, stream.actorParams, sizeof(constants.actorParams));
            if (thermalRtv.ptr && d.family == level_transparent::Family::DistortColour) {
                constants.actorParams[0] = d.thermalHeat;
                constants.actorParams[1] = d.thermalTransparency;
            }
            std::memcpy(constants.affectParams, stream.affectParams, sizeof(constants.affectParams));
            std::memcpy(constants.hudParams, stream.hudParams, sizeof(constants.hudParams));
            std::memcpy(constants.hudDrops, stream.hudDrops, sizeof(constants.hudDrops));
            constants.screen[0] = static_cast<float>(view.width);
            constants.screen[1] = static_cast<float>(view.height);
            constants.screen[2] = stream.pdaAffects[2];
            constants.screen[3] = stream.pdaAffects[0];
            std::memcpy(bytes + static_cast<std::size_t>(b0Offset),
                &constants, sizeof(constants));

            D3D12_GPU_VIRTUAL_ADDRESS paletteGpu = 0;
            if (p.influences != 0u)
            {
                const UINT64 palOffset = paletteBase +
                    static_cast<UINT64>(paletteIndex) *
                        ShadowModels::kPaletteBytes;
                if (bytes == nullptr ||
                    palOffset + ShadowModels::kPaletteBytes >
                        target.uploadSize_)
                {
                    return R5_UNEXPECTED;
                }
                const std::vector<level_skin::Bone>& bones =
                    d.model.palette;
                static_assert(sizeof(level_skin::Bone) == 48,
                    "transparent palette bones must be 48 bytes");
                if (bones.size() > TransparentPipeline::kPaletteBones)
                    return R5_UNEXPECTED;
                const std::size_t palBytes =
                    bones.size() * sizeof(level_skin::Bone);
                BYTE* pal = bytes + static_cast<std::size_t>(palOffset);
                if (palBytes != 0)
                    std::memcpy(pal, bones.data(), palBytes);
                std::memset(pal + palBytes, 0,
                    static_cast<std::size_t>(
                        ShadowModels::kPaletteBytes) - palBytes);
                paletteGpu = target.uploadGpu_ + palOffset;
                ++paletteIndex;
            }

            writeDrawSrvs(device, p, environment0, cpu, target.heapStride_);

            Target::Staged s{};
            s.ordinal = hud ? kMaxParticleOrdinal + d.ordinal : d.ordinal;
            s.hud = hud;
            s.family = p.family;
            s.influences = p.influences;
            s.vb0 = p.vb0;
            s.ib = p.ib;
            s.vb1 = p.vb1;
            s.twoSlots = !p.lightmap;
            s.b0 = target.uploadGpu_ + b0Offset;
            s.palette = paletteGpu;
            s.srv = gpu;
            if (p.lightmap)
            {
                s.type = p.receiptType;
                s.childOrVisual = d.level.visual;
                s.first = d.level.firstIndex;
                s.count = d.level.indexCount;
                s.baseVertex = static_cast<INT>(d.level.baseVertex);
                s.vertices = d.level.vertexCount;
            }
            else
            {
                s.type = d.model.type;
                s.childOrVisual = d.model.child;
                s.first = d.model.first;
                s.count = d.model.count;
                s.baseVertex = 0;
                s.vertices = d.model.vertices;
            }
            s.lodBits = bitsOf(d.lod);
            staged.push_back(s);
        }

        target.device_ = device;
        target.staged_ = std::move(staged);
        target.prepared_ = true;
        target.sampled_ = sampled;
        // HUD draws close the sorted phase: their biased ordinals are never
        // below a particle's, so only the final flush issues them.
        target.priorityEnd_ = priorityCount;
        target.cursorPriority_ = 0;
        target.sortedEnd_ = priorityCount + sortedCount + hudCount;
        target.cursorSorted_ = priorityCount;
        target.cursorGlass_ = priorityCount + sortedCount + hudCount;
        target.sortedDone_ = false;
        target.glassDone_ = false;
        return S_OK;
    }

    // Resolves one draw against the resident caches without recording or
    // writing anything: mesh or level views, borrowed texture resources and
    // their formats. Borrowed pointers stay in the prepared entry only.
    HRESULT preflight(ID3D12Device* device,
        const level_transparent::Stream& stream,
        const level_transparent::Draw& d, const ModelCache& models,
        ShadowModels& meshes, const TransparentCache& cache,
        std::vector<PreparedDraw>& prepared, std::size_t& skinned,
        bool& needsEnvironment)
    {
        const UINT family = static_cast<UINT>(d.family);
        if (family < 1u || family > 15u || family == 7u)
            return E_INVALIDARG;
        PreparedDraw p{};
        p.draw = &d;
        p.family = family;
        p.lightmap = (family ==
            static_cast<UINT>(level_transparent::Family::Lightmap));
        if (p.lightmap)
        {
            p.influences = 0;
            // Receipt type is the catalog visual type (0 full or 2
            // progressive), never the wallmark shader id.
            const level_catalog::VisualEntry* visual =
                level_catalog::instance().findVisual(d.level.visual);
            if (visual == nullptr)
                return R5_UNEXPECTED;
            p.receiptType = visual->type;
            ID3D12Resource* vertex = nullptr;
            ID3D12Resource* indices = nullptr;
            UINT64 vertexBytes = 0;
            UINT64 indexBytes = 0;
            HRESULT hr = levelLookup(false, false, d.level.vb, &vertex,
                &vertexBytes);
            if (FAILED(hr))
                return hr;
            hr = levelLookup(false, true, d.level.ib, &indices, &indexBytes);
            if (FAILED(hr))
                return hr;
            if (vertex == nullptr || indices == nullptr || vertexBytes == 0 ||
                indexBytes == 0 || vertexBytes > UINT_MAX ||
                indexBytes > UINT_MAX)
            {
                return E_INVALIDARG;
            }
            if (d.level.stride != level_wallmark::kStride ||
                d.level.vertexCount == 0 || d.level.indexCount == 0 ||
                (d.level.indexCount % 3u) != 0u)
            {
                return E_INVALIDARG;
            }
            const UINT64 vertexEnd =
                static_cast<UINT64>(d.level.baseVertex) +
                d.level.vertexCount;
            const UINT64 indexEnd =
                static_cast<UINT64>(d.level.firstIndex) + d.level.indexCount;
            if (vertexEnd > vertexBytes / d.level.stride ||
                indexEnd > indexBytes / sizeof(std::uint16_t))
            {
                return E_INVALIDARG;
            }
            p.vb0.BufferLocation = vertex->GetGPUVirtualAddress();
            p.vb0.SizeInBytes = static_cast<UINT>(vertexBytes);
            p.vb0.StrideInBytes = d.level.stride;
            p.ib.BufferLocation = indices->GetGPUVirtualAddress();
            p.ib.SizeInBytes = static_cast<UINT>(indexBytes);
            p.ib.Format = DXGI_FORMAT_R16_UINT;
            hr = textureResource(d.level.image, p.base, p.baseFormat,
                p.baseMips);
            if (FAILED(hr))
                return hr;
            hr = textureResource(d.hemiImage, p.hemi, p.hemiFormat,
                p.hemiMips);
            if (FAILED(hr))
                return hr;
            hr = textureResource(d.lightImage, p.light, p.lightFormat,
                p.lightMips);
            if (FAILED(hr))
                return hr;
            needsEnvironment = true;
        }
        else
        {
            const level_shadow_model::Draw& g = d.model;
            if (!g.mesh)
                return E_INVALIDARG;
            p.influences = g.mesh->influences;
            if (!TransparentPipeline::allowed(family, p.influences))
                return E_INVALIDARG;
            HRESULT hr = meshes.meshViews(device, stream.generation, g.mesh,
                p.vb0, p.ib);
            if (FAILED(hr))
                return hr;
            if (d.normals == nullptr)
                return E_INVALIDARG;
            hr = cache.lookup(d.normals.get(), p.vb1);
            if (FAILED(hr))
                return hr;
            if (d.base == nullptr)
                return E_INVALIDARG;
            hr = models.borrow(d.base.get(), &p.base);
            if (FAILED(hr))
                return hr;
            if (p.base == nullptr)
                return R5_UNEXPECTED;
            const D3D12_RESOURCE_DESC baseDesc = p.base->GetDesc();
            if (baseDesc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                baseDesc.DepthOrArraySize != 1 || baseDesc.MipLevels == 0 ||
                baseDesc.Format == DXGI_FORMAT_UNKNOWN ||
                (baseDesc.Flags &
                    D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
            {
                return R5_UNEXPECTED;
            }
            p.baseFormat = baseDesc.Format;
            p.baseMips = baseDesc.MipLevels;
            if (family ==
                static_cast<UINT>(level_transparent::Family::Environment))
            {
                if (d.cube == nullptr)
                    return E_INVALIDARG;
                hr = cache.lookup(d.cube.get(), p.cube);
                if (FAILED(hr))
                    return hr;
                if (p.cube == nullptr || !validCube(p.cube))
                    return R5_UNEXPECTED;
                const D3D12_RESOURCE_DESC cubeDesc = p.cube->GetDesc();
                p.cubeFormat = cubeDesc.Format;
                p.cubeMips = cubeDesc.MipLevels;
            }
            if (p.influences != 0u)
                ++skinned;
        }
        prepared.push_back(p);
        return S_OK;
    }

    static bool validCube(ID3D12Resource* resource) noexcept
    {
        if (resource == nullptr)
            return false;
        const D3D12_RESOURCE_DESC desc = resource->GetDesc();
        return desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D &&
            desc.Width != 0 && desc.Width == desc.Height &&
            desc.DepthOrArraySize == 6 && desc.MipLevels > 0 &&
            desc.Format != DXGI_FORMAT_UNKNOWN &&
            desc.SampleDesc.Count == 1 && desc.SampleDesc.Quality == 0 &&
            !(desc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE);
    }

    static HRESULT textureResource(std::uint32_t id, ID3D12Resource*& resource,
        DXGI_FORMAT& format, UINT& mips)
    {
        resource = nullptr;
        format = DXGI_FORMAT_UNKNOWN;
        mips = 0;
        ID3D12Resource* borrowed = nullptr;
        D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
        D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
        D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
        HRESULT hr = textureLookup(id, &borrowed, &desc, &cpu, &gpu);
        if (FAILED(hr))
            return hr;
        if (borrowed == nullptr || cpu.ptr == 0 || gpu.ptr == 0 ||
            desc.Format == DXGI_FORMAT_UNKNOWN ||
            desc.ViewDimension != D3D12_SRV_DIMENSION_TEXTURE2D)
        {
            return R5_UNEXPECTED;
        }
        const D3D12_RESOURCE_DESC rd = borrowed->GetDesc();
        if (rd.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
            rd.DepthOrArraySize != 1 || rd.MipLevels == 0 ||
            rd.Format != desc.Format ||
            (rd.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
        {
            return R5_UNEXPECTED;
        }
        resource = borrowed;
        format = desc.Format;
        mips = rd.MipLevels;
        return S_OK;
    }

    HRESULT ensureHeap(ID3D12Device* device, Target& target,
        std::size_t draws)
    {
        const UINT64 needed64 =
            static_cast<UINT64>(draws) * static_cast<UINT64>(kSrvPerDraw);
        if (needed64 > static_cast<UINT64>((std::numeric_limits<UINT>::max)()))
            return E_INVALIDARG;
        const UINT needed = static_cast<UINT>(needed64);
        if (needed == 0)
            return S_OK; // grow-only: keep whatever is committed
        if (target.heap_ && target.heapCapacity_ >= needed)
            return S_OK;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> fresh;
        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heapDesc.NumDescriptors = needed;
        heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        HRESULT hr = device->CreateDescriptorHeap(&heapDesc,
            IID_PPV_ARGS(&fresh));
        if (FAILED(hr) || !fresh)
            return FAILED(hr) ? hr : E_FAIL;
        const UINT stride = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        if (stride == 0)
            return R5_UNEXPECTED;
        target.heap_ = std::move(fresh);
        target.heapCapacity_ = needed;
        target.heapStride_ = stride;
        return S_OK;
    }

    HRESULT ensureUpload(ID3D12Device* device, Target& target,
        std::size_t draws, std::size_t skinned)
    {
        const UINT64 size = static_cast<UINT64>(draws) * kB0BlockBytes +
            static_cast<UINT64>(skinned) * ShadowModels::kPaletteBytes;
        if (size == 0)
        {
            if (target.upload_ && target.uploadCpu_ != nullptr)
            {
                target.upload_->Unmap(0, nullptr);
                target.uploadCpu_ = nullptr;
            }
            target.upload_.Reset();
            target.uploadGpu_ = 0;
            target.uploadSize_ = 0;
            return S_OK;
        }
        if (target.upload_ && target.uploadSize_ >= size)
            return S_OK; // reusable: the committed buffer still fits
        if (target.upload_ && target.uploadCpu_ != nullptr)
        {
            target.upload_->Unmap(0, nullptr);
            target.uploadCpu_ = nullptr;
        }
        target.upload_.Reset();
        target.uploadGpu_ = 0;
        target.uploadSize_ = 0;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_UPLOAD;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = size;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
        HRESULT hr = device->CreateCommittedResource(&heap,
            D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
            IID_PPV_ARGS(&buffer));
        if (FAILED(hr) || !buffer)
            return FAILED(hr) ? hr : E_FAIL;
        void* cpu = nullptr;
        const D3D12_RANGE noRead{0, 0}; // write-only fill
        hr = buffer->Map(0, &noRead, &cpu);
        if (FAILED(hr) || cpu == nullptr)
            return FAILED(hr) ? hr : E_FAIL;
        target.upload_ = std::move(buffer);
        target.uploadCpu_ = cpu;
        target.uploadGpu_ = target.upload_->GetGPUVirtualAddress();
        if (target.uploadGpu_ == 0)
        {
            target.upload_->Unmap(0, nullptr);
            target.uploadCpu_ = nullptr;
            target.upload_.Reset();
            return R5_UNEXPECTED;
        }
        target.uploadSize_ = size;
        return S_OK;
    }

    static void writeSrv2d(ID3D12Device* device, ID3D12Resource* resource,
        DXGI_FORMAT format, UINT mips, D3D12_CPU_DESCRIPTOR_HANDLE dst)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = format;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping =
            D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MostDetailedMip = 0;
        view.Texture2D.MipLevels = mips;
        view.Texture2D.PlaneSlice = 0;
        view.Texture2D.ResourceMinLODClamp = 0.0f;
        device->CreateShaderResourceView(resource, &view, dst);
    }

    static void writeSrvCube(ID3D12Device* device, ID3D12Resource* resource,
        DXGI_FORMAT format, UINT mips, D3D12_CPU_DESCRIPTOR_HANDLE dst)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = format;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
        view.Shader4ComponentMapping =
            D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.TextureCube.MostDetailedMip = 0;
        view.TextureCube.MipLevels = mips;
        view.TextureCube.ResourceMinLODClamp = 0.0f;
        device->CreateShaderResourceView(resource, &view, dst);
    }

    static void writeNull2d(ID3D12Device* device,
        D3D12_CPU_DESCRIPTOR_HANDLE dst)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping =
            D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MostDetailedMip = 0;
        view.Texture2D.MipLevels = 1;
        view.Texture2D.PlaneSlice = 0;
        view.Texture2D.ResourceMinLODClamp = 0.0f;
        device->CreateShaderResourceView(nullptr, &view, dst);
    }

    static void writeNullCube(ID3D12Device* device,
        D3D12_CPU_DESCRIPTOR_HANDLE dst)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
        view.Shader4ComponentMapping =
            D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.TextureCube.MostDetailedMip = 0;
        view.TextureCube.MipLevels = 1;
        view.TextureCube.ResourceMinLODClamp = 0.0f;
        device->CreateShaderResourceView(nullptr, &view, dst);
    }

    // Writes the four contiguous SRVs of one staged draw at the validated
    // table start: t0 base, t1 hemi, t2 lightmap, t3 environment.
    void writeDrawSrvs(ID3D12Device* device, const PreparedDraw& p,
        ID3D12Resource* environment0, D3D12_CPU_DESCRIPTOR_HANDLE table,
        UINT stride)
    {
        if (p.lightmap)
        {
            writeSrv2d(device, p.base, p.baseFormat, p.baseMips,
                at(table, stride, 0));
            writeSrv2d(device, p.hemi, p.hemiFormat, p.hemiMips,
                at(table, stride, 1));
            writeSrv2d(device, p.light, p.lightFormat, p.lightMips,
                at(table, stride, 2));
            const D3D12_RESOURCE_DESC envDesc = environment0->GetDesc();
            writeSrvCube(device, environment0, envDesc.Format,
                envDesc.MipLevels, at(table, stride, 3));
            return;
        }
        writeSrv2d(device, p.base, p.baseFormat, p.baseMips,
            at(table, stride, 0));
        if (static_cast<level_transparent::Family>(p.family) == level_transparent::Family::PdaScreen && pdaScreen)
            writeSrv2d(device, pdaScreen, pdaScreen->GetDesc().Format, 1,
                at(table, stride, 1));
        else
            writeNull2d(device, at(table, stride, 1));
        writeNull2d(device, at(table, stride, 2));
        if (p.cube != nullptr)
            writeSrvCube(device, p.cube, p.cubeFormat, p.cubeMips,
                at(table, stride, 3));
        else
            writeNullCube(device, at(table, stride, 3));
    }

    static D3D12_CPU_DESCRIPTOR_HANDLE at(
        D3D12_CPU_DESCRIPTOR_HANDLE table, UINT stride, UINT index) noexcept
    {
        table.ptr += static_cast<SIZE_T>(stride) * static_cast<SIZE_T>(index);
        return table;
    }

    HRESULT issue(ID3D12GraphicsCommandList* list, Target& target,
        UINT phase, UINT ordinal, D3D12_CPU_DESCRIPTOR_HANDLE rtv,
        D3D12_CPU_DESCRIPTOR_HANDLE dsv, const D3D12_VIEWPORT& viewport,
        const D3D12_RECT& scissor)
    {
        if (list == nullptr)
            return E_POINTER;
        if (rtv.ptr == 0 || dsv.ptr == 0)
            return E_POINTER;
        if (phase != kPhaseSorted && phase != kPhaseGlass && phase != kPhasePriority)
            return E_INVALIDARG;
        if (ordinal != kFlushAll && ordinal >= kMaxParticleOrdinal)
            return E_INVALIDARG;
        if (viewport.Width <= 0.0f || viewport.Height <= 0.0f ||
            scissor.right <= scissor.left || scissor.bottom <= scissor.top)
        {
            return E_INVALIDARG;
        }
        if (!target.prepared_ || target.device_ == nullptr)
            return R5_UNEXPECTED;
        if (phase == kPhaseSorted && target.cursorPriority_ < target.priorityEnd_)
        {
            // Priority-1 meshes left over from the additive slice draw first.
            const HRESULT hr = issue(list, target, kPhasePriority, kFlushAll,
                rtv, dsv, viewport, scissor);
            if (FAILED(hr))
                return hr;
        }
        const bool priorityPhase = (phase == kPhasePriority);
        const std::size_t sortedCount = target.sortedEnd_;
        const bool sortedPhase = (phase == kPhaseSorted);
        if (!level_transparent::phaseMayIssue(phase == kPhaseGlass, target.sortedDone_))
            return R5_UNEXPECTED;
        std::size_t& cursor = priorityPhase ? target.cursorPriority_
            : sortedPhase ? target.cursorSorted_ : target.cursorGlass_;
        const std::size_t end = priorityPhase ? target.priorityEnd_
            : sortedPhase ? sortedCount : target.staged_.size();
        if (cursor > end || end > target.staged_.size())
            return R5_UNEXPECTED;

        // Pre-scan before recording anything: consume staged meshes below
        // the next particle ordinal, fail closed on an exact overlap.
        std::size_t count = 0;
        while (cursor + count < end &&
            target.staged_[cursor + count].ordinal < ordinal)
        {
            ++count;
        }
        if (ordinal != kFlushAll && cursor + count < end &&
            target.staged_[cursor + count].ordinal == ordinal)
        {
            return E_INVALIDARG; // mesh/particle ordinal overlap
        }
        if (ordinal == kFlushAll)
            count = end - cursor;

        if (count == 0)
        {
            if (ordinal == kFlushAll)
            {
                if (sortedPhase)
                    target.sortedDone_ = true;
                else if (!priorityPhase)
                    target.glassDone_ = true;
            }
            return S_OK;
        }
        if (!target.heap_)
            return R5_UNEXPECTED;

        ID3D12DescriptorHeap* srvHeap = nullptr;
        ID3D12DescriptorHeap* samplerHeap = nullptr;
        HRESULT hr = textureTables(&srvHeap, &samplerHeap);
        if (FAILED(hr))
            return hr;
        if (samplerHeap == nullptr)
            return R5_UNEXPECTED;
        const D3D12_GPU_DESCRIPTOR_HANDLE samplerTable =
            samplerHeap->GetGPUDescriptorHandleForHeapStart();
        if (samplerTable.ptr == 0)
            return R5_UNEXPECTED;

        if (target.sampled_)
        {
            const UINT64 words = static_cast<UINT64>(count) *
                static_cast<UINT64>(kReceiptWords);
            if (words > static_cast<UINT64>(
                    (std::numeric_limits<std::size_t>::max)()) -
                    target.issued_.size())
            {
                return E_INVALIDARG;
            }
            target.issued_.reserve(target.issued_.size() +
                static_cast<std::size_t>(words));
        }

        ID3D12RootSignature* root = pipeline_.root();
        if (root == nullptr)
            return R5_UNEXPECTED;
        ID3D12DescriptorHeap* heaps[2] = {target.heap_.Get(), samplerHeap};
        list->SetDescriptorHeaps(2, heaps);
        list->SetGraphicsRootSignature(root);
        list->IASetPrimitiveTopology(
            D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->SetGraphicsRootDescriptorTable(
            TransparentPipeline::kTableSampler, samplerTable);
        list->RSSetViewports(1, &viewport);
        list->RSSetScissorRects(1, &scissor);
        list->OMSetRenderTargets(1, &rtv, FALSE, &dsv);

        for (std::size_t k = 0; k < count; ++k)
        {
            const Target::Staged& s = target.staged_[cursor + k];
            ID3D12PipelineState* pso =
                pipeline_.pso(s.family, s.influences);
            if (thermalRtv.ptr) {
                const bool hard = s.family == static_cast<UINT>(level_transparent::Family::DistortColour);
                if (hard) {
                    const HRESULT result = pipeline_.heatPso(s.influences, pso);
                    if (FAILED(result)) return result;
                }
                const D3D12_CPU_DESCRIPTOR_HANDLE targets[] = {rtv, thermalRtv};
                list->OMSetRenderTargets(hard ? 2 : 1, targets, FALSE, &dsv);
            }
            if (pso == nullptr)
                return R5_UNEXPECTED;
            list->SetPipelineState(pso);
            list->SetGraphicsRootConstantBufferView(
                TransparentPipeline::kRootConstants, s.b0);
            if (s.influences != 0u)
            {
                if (s.palette == 0)
                    return R5_UNEXPECTED;
                list->SetGraphicsRootConstantBufferView(
                    TransparentPipeline::kRootPalette, s.palette);
            }
            list->SetGraphicsRootDescriptorTable(
                TransparentPipeline::kTableSrv, s.srv);
            if (s.twoSlots)
            {
                const D3D12_VERTEX_BUFFER_VIEW views[2] = {s.vb0, s.vb1};
                list->IASetVertexBuffers(0, 2, views);
            }
            else
            {
                list->IASetVertexBuffers(0, 1, &s.vb0);
            }
            list->IASetIndexBuffer(&s.ib);
            if (s.hud)
            {
                D3D12_VIEWPORT near_ = viewport;
                near_.MinDepth = 0.0f;
                near_.MaxDepth = level_transparent::kHudMaxDepth;
                list->RSSetViewports(1, &near_);
            }
            list->DrawIndexedInstanced(s.count, 1, s.first, s.baseVertex, 0);
            if (s.hud)
                list->RSSetViewports(1, &viewport);

            if (target.sampled_)
            {
                const std::uint32_t row[kReceiptWords] = {
                    s.hud ? kPhaseHudSorted : phase,
                    s.hud ? s.ordinal - kMaxParticleOrdinal : s.ordinal,
                    s.family,
                    s.type,
                    s.influences,
                    s.childOrVisual,
                    s.first,
                    s.count,
                    s.vertices,
                    s.lodBits,
                };
                target.issued_.insert(target.issued_.end(), row,
                    row + kReceiptWords);
            }
        }
        cursor += count;
        if (ordinal == kFlushAll)
        {
            if (sortedPhase)
                target.sortedDone_ = true;
            else if (!priorityPhase)
                target.glassDone_ = true;
        }
        return S_OK;
    }

    TransparentPipeline pipeline_;
};

} // namespace r5::native
