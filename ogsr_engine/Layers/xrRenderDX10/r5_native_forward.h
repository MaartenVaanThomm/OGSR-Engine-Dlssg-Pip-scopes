#pragma once

// r5_native_forward.h - N7 M4 native priority-one Vertex + Water forward pass.
//
// Author - DeepSeek V4.1 Flash (OpenCode Go).
// N7 M4 Water integration by DeepSeek V4.1 Flash (OpenCode Go).
//
// Header-only D3D12 pass over the frozen level_forward stream. One shared
// ForwardPass owns the root signature, compiled strict O3 SM5 shaders and
// PSO, and is reset only on idle drain/reset. Per-view per-retired-slot
// Target owns the tight posted-draw receipt rows, the dedicated water SRV
// heap (ten fresh descriptors per water draw, bounded by kMaxDraws) and the
// Scene-sized RGBA16F pre-forward snapshot, both allocated only when water
// draws are present and released on idle reset or inactive slots. All
// draws are issued in original stream order with original ordinals:
// Kind::Vertex under the unchanged vertex PSO/root, Kind::Water under the
// shared WaterPipeline with b0 built once per view through buildConstants
// and a 512-byte retired arena upload (never read back). Normal VB/IB ranges
// come from levelLookup, base images from textureLookup and the two
// descriptor heaps plus level sampler from textureTables. Vertex b0 is root
// constants (44 words, <= 60); water b0 is a CBV over the 512-byte upload.
// Scene enters and exits RENDER_TARGET, camera depth stays DEPTH_WRITE; the
// caller snapshots Scene after Lit before any forward draw and restores
// deferred state after the following particle pass.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <cwchar>
#include <wrl/client.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "../../Include/r5_diag_gate.h"
#include "../../Include/level_forward.h"
#include "../../Include/level_forward_shader.h"
#include "../../Include/level_water_shader.h"
#include "../../Include/level_view.h"
#include "r5_native_arena.h"
#include "r5_native_level.h"
#include "r5_native_models.h"
#include "r5_native_textures.h"
#include "r5_native_water_pipeline.h"

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

class ForwardPass
{
public:
    static constexpr UINT kRootWords = 44;
    static constexpr UINT kReceiptWords = 14u;
    static constexpr std::size_t kReceiptRowBytes =
        kReceiptWords * sizeof(std::uint32_t);
    static constexpr UINT kWaterSrvCount = 10u;
    static constexpr UINT kWaterUploadBytes = 512u;
    static constexpr UINT kMaxSnapshotDimension = 16384u;
    static constexpr UINT64 kMaxSnapshotPixels = 33554432ull;
    static_assert(kRootWords <= 60u,
        "forward root constants must stay within sixty words");
    static_assert(kReceiptRowBytes == 56u,
        "forward receipt rows must stay 56 bytes");
    static_assert(sizeof(level_water_shader::Constants) == 368u,
        "water constants must be 368 bytes");
    static_assert(offsetof(level_water_shader::Constants, forward) == 0u &&
        offsetof(level_water_shader::Constants, view) == 176u &&
        offsetof(level_water_shader::Constants, projection) == 240u &&
        offsetof(level_water_shader::Constants, eyeTime) == 304u &&
        offsetof(level_water_shader::Constants, sky) == 320u &&
        offsetof(level_water_shader::Constants, fogParams) == 336u &&
        offsetof(level_water_shader::Constants, screen) == 352u,
        "water constants layout must match the flat cbuffer");

    class Target
    {
    public:
        Target() = default;
        Target(const Target&) = delete;
        Target& operator=(const Target&) = delete;
        Target(Target&& other) noexcept = default;
        Target& operator=(Target&& other) noexcept = default;

        void reset() noexcept
        {
            releaseResources();
            issued_.clear();
            generation_ = 0;
            prepared_ = false;
        }

        HRESULT prepare(ID3D12Device* device,
            const level_forward::Stream& stream, UINT width,
            UINT height) noexcept
        {
            issued_.clear();
            generation_ = 0;
            prepared_ = false;
            if (!stream.active || stream.generation == 0 ||
                stream.draws.size() > level_forward::kMaxDraws)
            {
                releaseResources();
                return E_INVALIDARG;
            }
            const UINT waterCount = countWater(stream);
            if (waterCount != 0)
            {
                if (device == nullptr || width == 0 || height == 0 ||
                    width > kMaxSnapshotDimension ||
                    height > kMaxSnapshotDimension ||
                    static_cast<UINT64>(width) *
                        static_cast<UINT64>(height) > kMaxSnapshotPixels ||
                    waterCount > level_forward::kMaxDraws ||
                    waterCount > (std::numeric_limits<UINT>::max)() /
                        kWaterSrvCount)
                {
                    releaseResources();
                    return E_INVALIDARG;
                }
                if (device_ != nullptr && device_ != device)
                {
                    releaseResources();
                    return R5_UNEXPECTED;
                }
                const UINT descriptors = waterCount * kWaterSrvCount;
                try
                {
                    if (!heap_ || descriptorCount_ != descriptors)
                    {
                        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> fresh;
                        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
                        heapDesc.Type =
                            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
                        heapDesc.NumDescriptors = descriptors;
                        heapDesc.Flags =
                            D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
                        HRESULT hr = device->CreateDescriptorHeap(
                            &heapDesc, IID_PPV_ARGS(&fresh));
                        if (FAILED(hr) || !fresh)
                            return failPrepare(
                                FAILED(hr) ? hr : E_FAIL);
                        const UINT stride =
                            device->GetDescriptorHandleIncrementSize(
                                D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
                        if (stride == 0)
                            return failPrepare(R5_UNEXPECTED);
                        heap_ = std::move(fresh);
                        descriptorCount_ = descriptors;
                        stride_ = stride;
                    }
                    if (!snapshot_ || snapshotWidth_ != width ||
                        snapshotHeight_ != height)
                    {
                        Microsoft::WRL::ComPtr<ID3D12Resource> fresh;
                        D3D12_HEAP_PROPERTIES heap{};
                        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
                        D3D12_RESOURCE_DESC desc{};
                        desc.Dimension =
                            D3D12_RESOURCE_DIMENSION_TEXTURE2D;
                        desc.Width = width;
                        desc.Height = height;
                        desc.DepthOrArraySize = 1;
                        desc.MipLevels = 1;
                        desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
                        desc.SampleDesc.Count = 1;
                        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
                        desc.Flags = D3D12_RESOURCE_FLAG_NONE;
                        const HRESULT hr = device->CreateCommittedResource(
                            &heap, D3D12_HEAP_FLAG_NONE, &desc,
                            D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                            IID_PPV_ARGS(&fresh));
                        if (FAILED(hr) || !fresh)
                            return failPrepare(
                                FAILED(hr) ? hr : E_FAIL);
                        snapshot_ = std::move(fresh);
                        snapshotWidth_ = width;
                        snapshotHeight_ = height;
                        snapshotState_ =
                            D3D12_RESOURCE_STATE_COPY_DEST;
                    }
                    issued_.reserve(stream.draws.size());
                }
                catch (...)
                {
                    return failPrepare(E_OUTOFMEMORY);
                }
                device_ = device;
                waterCount_ = waterCount;
            }
            else
            {
                releaseResources();
                try
                {
                    issued_.reserve(stream.draws.size());
                }
                catch (...)
                {
                    issued_.clear();
                    return E_OUTOFMEMORY;
                }
            }
            generation_ = stream.generation;
            prepared_ = true;
            return S_OK;
        }

        // Snapshots Scene into the target-owned default RGBA16F texture:
        // Scene RT -> COPY_SOURCE -> RT, snapshot COPY_DEST ->
        // PIXEL_SHADER_RESOURCE. A later record transitions the snapshot
        // back to COPY_DEST before its next copy.
        HRESULT captureScene(ID3D12GraphicsCommandList* list,
            ID3D12Resource* scene) noexcept
        {
            if (list == nullptr || scene == nullptr || !prepared_ ||
                waterCount_ == 0 || !snapshot_ ||
                snapshotWidth_ == 0 || snapshotHeight_ == 0)
            {
                return R5_UNEXPECTED;
            }
            const D3D12_RESOURCE_DESC snapshotDesc =
                snapshot_->GetDesc();
            const D3D12_RESOURCE_DESC sceneDesc = scene->GetDesc();
            if (snapshotDesc.Dimension !=
                    D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                snapshotDesc.Format !=
                    DXGI_FORMAT_R16G16B16A16_FLOAT ||
                snapshotDesc.Width != snapshotWidth_ ||
                snapshotDesc.Height != snapshotHeight_ ||
                snapshotDesc.DepthOrArraySize != 1 ||
                snapshotDesc.MipLevels != 1 ||
                snapshotDesc.SampleDesc.Count != 1 ||
                snapshotDesc.SampleDesc.Quality != 0 ||
                sceneDesc.Dimension !=
                    D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                sceneDesc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT ||
                sceneDesc.Width != snapshotWidth_ ||
                sceneDesc.Height != snapshotHeight_ ||
                sceneDesc.DepthOrArraySize != 1 ||
                sceneDesc.MipLevels != 1 ||
                sceneDesc.SampleDesc.Count != 1 ||
                sceneDesc.SampleDesc.Quality != 0 ||
                (sceneDesc.Flags &
                    D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
            {
                return E_INVALIDARG;
            }
            if (snapshotState_ != D3D12_RESOURCE_STATE_COPY_DEST &&
                snapshotState_ !=
                    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)
            {
                return R5_UNEXPECTED;
            }
            if (snapshotState_ ==
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)
            {
                const D3D12_RESOURCE_BARRIER toCopyDest = transition(
                    snapshot_.Get(),
                    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                    D3D12_RESOURCE_STATE_COPY_DEST);
                list->ResourceBarrier(1, &toCopyDest);
            }
            const D3D12_RESOURCE_BARRIER sceneToSource = transition(
                scene, D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_COPY_SOURCE);
            list->ResourceBarrier(1, &sceneToSource);
            D3D12_TEXTURE_COPY_LOCATION destination{};
            destination.pResource = snapshot_.Get();
            destination.Type =
                D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            destination.SubresourceIndex = 0;
            D3D12_TEXTURE_COPY_LOCATION source{};
            source.pResource = scene;
            source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            source.SubresourceIndex = 0;
            list->CopyTextureRegion(&destination, 0, 0, 0, &source,
                nullptr);
            const D3D12_RESOURCE_BARRIER sceneToTarget = transition(
                scene, D3D12_RESOURCE_STATE_COPY_SOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET);
            list->ResourceBarrier(1, &sceneToTarget);
            const D3D12_RESOURCE_BARRIER snapshotToSrv = transition(
                snapshot_.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            list->ResourceBarrier(1, &snapshotToSrv);
            snapshotState_ =
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            return S_OK;
        }

        bool prepared() const noexcept { return prepared_; }
        std::uint32_t generation() const noexcept { return generation_; }
        bool hasWater() const noexcept
        {
            return prepared_ && waterCount_ != 0;
        }
        UINT64 count() const noexcept
        {
            return snapshot_ ? 1ull : 0ull;
        }
        void clearIssued() noexcept { issued_.clear(); }
        std::vector<level_forward::Draw>& issued() noexcept
        {
            return issued_;
        }
        const std::vector<level_forward::Draw>& issued() const noexcept
        {
            return issued_;
        }

    private:
        friend class ForwardPass;
        static UINT countWater(
            const level_forward::Stream& stream) noexcept
        {
            UINT count = 0;
            for (const level_forward::Draw& draw : stream.draws)
            {
                if (draw.kind == level_forward::Kind::Water)
                    ++count;
            }
            return count;
        }
        static D3D12_RESOURCE_BARRIER transition(ID3D12Resource* resource,
            D3D12_RESOURCE_STATES before,
            D3D12_RESOURCE_STATES after) noexcept
        {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource = resource;
            barrier.Transition.StateBefore = before;
            barrier.Transition.StateAfter = after;
            barrier.Transition.Subresource =
                D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            return barrier;
        }
        void releaseResources() noexcept
        {
            heap_.Reset();
            snapshot_.Reset();
            descriptorCount_ = 0;
            stride_ = 0;
            waterCount_ = 0;
            snapshotWidth_ = 0;
            snapshotHeight_ = 0;
            snapshotState_ = D3D12_RESOURCE_STATE_COPY_DEST;
            device_ = nullptr;
        }
        HRESULT failPrepare(HRESULT hr) noexcept
        {
            releaseResources();
            issued_.clear();
            generation_ = 0;
            prepared_ = false;
            return FAILED(hr) ? hr : E_FAIL;
        }
        std::vector<level_forward::Draw> issued_;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
        Microsoft::WRL::ComPtr<ID3D12Resource> snapshot_;
        ID3D12Device* device_ = nullptr;
        UINT descriptorCount_ = 0;
        UINT stride_ = 0;
        UINT waterCount_ = 0;
        UINT snapshotWidth_ = 0;
        UINT snapshotHeight_ = 0;
        D3D12_RESOURCE_STATES snapshotState_ =
            D3D12_RESOURCE_STATE_COPY_DEST;
        std::uint32_t generation_ = 0;
        bool prepared_ = false;
    };

    ForwardPass() = default;
    ForwardPass(const ForwardPass&) = delete;
    ForwardPass& operator=(const ForwardPass&) = delete;
    ~ForwardPass() = default;

    static bool streamGate(const level_view::View& view) noexcept
    {
        try
        {
            if (!level_forward::validateMaterials(view.forward,
                    level_catalog::instance(), level_texture::instance(),
                    false))
            {
                return false;
            }
        }
        catch (...)
        {
            return false;
        }
        if (view.forward.active != view.particles.active)
            return false;
        if (view.forward.active &&
            view.forward.generation != view.particles.generation)
        {
            return false;
        }
        return true;
    }

    static bool hasWater(const level_forward::Stream& stream) noexcept
    {
        for (const level_forward::Draw& draw : stream.draws)
        {
            if (draw.kind == level_forward::Kind::Water)
                return true;
        }
        return false;
    }

    static bool buildConstants(const level_view::View& view,
        level_forward_shader::Constants& out) noexcept
    {
        level_forward_shader::Constants constants{};
        if (!fogPlane(view, constants.fogPlane))
            return false;
        for (float value : view.forward.ambient)
        {
            if (!std::isfinite(value))
                return false;
        }
        for (float value : view.forward.hemi)
        {
            if (!std::isfinite(value))
                return false;
        }
        for (float value : view.forward.sunDirection)
        {
            if (!std::isfinite(value))
                return false;
        }
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            const float sun = view.direct.sun[axis];
            const float fog = view.atmosphere.fog[axis];
            if (!std::isfinite(sun) || !std::isfinite(fog))
                return false;
            constants.sunColor[axis] = sun;
            constants.fogColor[axis] = fog;
        }
        std::memcpy(constants.viewProjection, view.viewProjection,
            sizeof constants.viewProjection);
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            constants.ambient[axis] = view.forward.ambient[axis];
            constants.hemi[axis] = view.forward.hemi[axis];
            constants.sunDirection[axis] = view.forward.sunDirection[axis];
        }
        constants.flags[0] = view.forward.heightFog ? 1.0f : 0.0f;
        out = constants;
        return true;
    }

    // Water b0: the exact ForwardConstants layout first, then view,
    // projection, eyeTime (eye xyz + weather seconds), sky (atmosphere rgb
    // + raw sky rotation), fogParams (-n/(f-n), n, f, 1/(f-n)) and screen
    // (width, height, 1/width, 1/height). flags.w = rain_density, 0 when dry
    // (only the rain shader reads it); missing or nonfinite inputs fail closed.
    // Rain is native-only: hybrid keeps its M1 output and still stops on it.
    static bool buildWaterConstants(const level_view::View& view,
        level_water_shader::Constants& out) noexcept
    {
        static const bool nativeOnly = r5_diag_gate::has("-r5_native_only");
        if (view.lighting.rain > 0.0f && !nativeOnly)
            return false;
        if (!view.lighting.active || !view.weather.active ||
            !std::isfinite(view.lighting.rain) || view.lighting.rain < 0.0f ||
            view.width == 0u || view.height == 0u)
        {
            return false;
        }
        level_water_shader::Constants constants{};
        if (!buildConstants(view, constants.forward))
            return false;
        if (!std::isfinite(view.lighting.environment[3]))
            return false;
        constants.forward.flags[1] =
            view.forward.underground ? 1.0f : 0.0f;
        constants.forward.flags[2] = view.lighting.environment[3];
        constants.forward.flags[3] = view.lighting.rain > 0.0f ? view.lighting.rain : 0.0f;
        for (std::size_t i = 0; i < 16; ++i)
        {
            if (!std::isfinite(view.lighting.view[i]) ||
                !std::isfinite(view.lighting.projection[i]))
            {
                return false;
            }
            constants.view[i] = view.lighting.view[i];
            constants.projection[i] = view.lighting.projection[i];
        }
        for (std::size_t axis = 0; axis < 3; ++axis)
        {
            if (!std::isfinite(view.wallmarks.eye[axis]) ||
                !std::isfinite(view.atmosphere.sky[axis]))
            {
                return false;
            }
            constants.eyeTime[axis] = view.wallmarks.eye[axis];
            constants.sky[axis] = view.atmosphere.sky[axis];
        }
        if (!std::isfinite(view.weather.time) ||
            !std::isfinite(view.forward.skyRotation))
        {
            return false;
        }
        constants.eyeTime[3] = view.weather.time;
        constants.sky[3] = view.forward.skyRotation;
        const float fogNear = view.atmosphere.fogNear;
        const float fogFar = view.atmosphere.fogFar;
        if (!std::isfinite(fogNear) || !std::isfinite(fogFar) ||
            fogNear < 0.0f || !(fogFar > fogNear))
        {
            return false;
        }
        const float range = fogFar - fogNear;
        if (!std::isfinite(range) || !(range > 0.0f))
            return false;
        constants.fogParams[0] = -fogNear / range;
        constants.fogParams[1] = fogNear;
        constants.fogParams[2] = fogFar;
        constants.fogParams[3] = 1.0f / range;
        for (float value : constants.fogParams)
        {
            if (!std::isfinite(value))
                return false;
        }
        constants.screen[0] = static_cast<float>(view.width);
        constants.screen[1] = static_cast<float>(view.height);
        constants.screen[2] = 1.0f / constants.screen[0];
        constants.screen[3] = 1.0f / constants.screen[1];
        for (float value : constants.screen)
        {
            if (!std::isfinite(value))
                return false;
        }
        out = constants;
        return true;
    }

    static bool validateView(const level_view::View& view) noexcept
    {
        if (!streamGate(view))
            return false;
        if (view.forward.active)
        {
            level_forward_shader::Constants constants{};
            if (!buildConstants(view, constants))
                return false;
            if (hasWater(view.forward))
            {
                level_water_shader::Constants water{};
                if (!buildWaterConstants(view, water))
                    return false;
            }
        }
        return true;
    }

    HRESULT prepare(ID3D12Device* device) noexcept
    {
        if (device == nullptr)
            return E_INVALIDARG;
        if (ready_)
            return device_ == device ? S_OK : R5_UNEXPECTED;
        try
        {
            Microsoft::WRL::ComPtr<ID3DBlob> vs;
            Microsoft::WRL::ComPtr<ID3DBlob> ps;
            HRESULT hr = compileStage("VSMain", "vs_5_0", vs);
            if (FAILED(hr))
                return fail(hr);
            hr = compileStage("PSMain", "ps_5_0", ps);
            if (FAILED(hr))
                return fail(hr);
            hr = reflectVertex(vs.Get());
            if (FAILED(hr))
                return fail(hr);
            hr = reflectPixel(ps.Get());
            if (FAILED(hr))
                return fail(hr);
            hr = createRoot(device);
            if (FAILED(hr))
                return fail(hr);
            hr = createPso(device, vs.Get(), ps.Get(), level_forward::Kind::Vertex, pso_);
            if (FAILED(hr))
                return fail(hr);
            // OGSR priority-one variants (GPT-6.3 Astra, Codex).
            Microsoft::WRL::ComPtr<ID3DBlob> extraVs, extraPs;
            hr = compileStage("VSPlane", "vs_5_0", extraVs);
            if (SUCCEEDED(hr))
                hr = compileStage("PSPlane", "ps_5_0", extraPs);
            if (SUCCEEDED(hr))
                hr = createPso(device, extraVs.Get(), extraPs.Get(), level_forward::Kind::LightPlane, plane_);
            if (FAILED(hr))
                return fail(hr);
            extraVs.Reset();
            extraPs.Reset();
            hr = compileStage("VSPreserve", "vs_5_0", extraVs);
            if (SUCCEEDED(hr))
                hr = compileStage("PSPreserve", "ps_5_0", extraPs);
            if (SUCCEEDED(hr))
                hr = createPso(device, extraVs.Get(), extraPs.Get(), level_forward::Kind::SelfLight, preserve_);
            if (FAILED(hr))
                return fail(hr);
            vs_ = std::move(vs);
            ps_ = std::move(ps);
            device_ = device;
            ready_ = true;
            return S_OK;
        }
        catch (...)
        {
            return fail(E_FAIL);
        }
    }

    HRESULT record(ID3D12GraphicsCommandList* list,
        const level_view::View& view, Target& target,
        D3D12_CPU_DESCRIPTOR_HANDLE sceneRtv,
        D3D12_CPU_DESCRIPTOR_HANDLE cameraDsv,
        const D3D12_VIEWPORT& viewport,
        const D3D12_RECT& scissor,
        WaterPipeline* waterPipeline = nullptr,
        FrameArena* arena = nullptr,
        ID3D12Resource* position = nullptr,
        ID3D12Resource* accum = nullptr,
        const ModelCache* models = nullptr,
        ID3D12Resource* sky0 = nullptr,
        ID3D12Resource* sky1 = nullptr) noexcept
    {
        target.clearIssued();
        if (list == nullptr || sceneRtv.ptr == 0 || cameraDsv.ptr == 0)
            return E_INVALIDARG;
        if (!ready_ || device_ == nullptr || !root_ || !pso_)
            return R5_UNEXPECTED;
        if (viewport.Width <= 0.0f || viewport.Height <= 0.0f ||
            scissor.right <= scissor.left ||
            scissor.bottom <= scissor.top)
        {
            return E_INVALIDARG;
        }
        if (!view.forward.active || !streamGate(view))
            return E_INVALIDARG;
        if (!target.prepared() ||
            target.generation() != view.forward.generation)
        {
            return R5_UNEXPECTED;
        }
        level_forward_shader::Constants constants{};
        if (!buildConstants(view, constants))
            return E_INVALIDARG;

        const bool waterPresent = hasWater(view.forward);
        level_water_shader::Constants waterConstants{};
        UploadSlice waterUpload{};
        if (waterPresent)
        {
            if (waterPipeline == nullptr ||
                waterPipeline->root() == nullptr ||
                waterPipeline->pso() == nullptr || waterPipeline->pso(true) == nullptr ||
                arena == nullptr ||
                position == nullptr || accum == nullptr ||
                models == nullptr || sky0 == nullptr || sky1 == nullptr ||
                !target.hasWater() || !target.heap_ ||
                !target.snapshot_ || target.stride_ == 0 ||
                target.descriptorCount_ <
                    target.waterCount_ * kWaterSrvCount ||
                target.snapshotState_ !=
                    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)
            {
                return E_INVALIDARG;
            }
            if (!buildWaterConstants(view, waterConstants))
                return E_INVALIDARG;
            const HRESULT uploadHr =
                arena->upload(kWaterUploadBytes, 256, waterUpload);
            if (FAILED(uploadHr))
                return uploadHr;
            if (waterUpload.cpu == nullptr ||
                waterUpload.gpu == 0 ||
                waterUpload.size < kWaterUploadBytes)
            {
                return R5_UNEXPECTED;
            }
            // Write-only retired upload: zero-pad to 512 bytes and never
            // read the resource back.
            std::memset(waterUpload.cpu, 0, kWaterUploadBytes);
            std::memcpy(waterUpload.cpu, &waterConstants,
                sizeof(waterConstants));
        }

        try
        {
            ID3D12DescriptorHeap* srvHeap = nullptr;
            ID3D12DescriptorHeap* samplerHeap = nullptr;
            HRESULT hr = textureTables(&srvHeap, &samplerHeap);
            if (FAILED(hr))
                return hr;
            if (srvHeap == nullptr || samplerHeap == nullptr ||
                srvHeap->GetDesc().Type !=
                    D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV ||
                samplerHeap->GetDesc().Type !=
                    D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER ||
                srvHeap->GetDesc().NumDescriptors == 0 ||
                samplerHeap->GetDesc().NumDescriptors == 0 ||
                !(srvHeap->GetDesc().Flags &
                    D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE) ||
                !(samplerHeap->GetDesc().Flags &
                    D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE))
            {
                return R5_UNEXPECTED;
            }
            const D3D12_GPU_DESCRIPTOR_HANDLE samplerTable =
                samplerHeap->GetGPUDescriptorHandleForHeapStart();
            if (samplerTable.ptr == 0)
                return R5_UNEXPECTED;

            struct PreparedDraw
            {
                const level_forward::Draw* draw = nullptr;
                ID3D12Resource* vertex = nullptr;
                ID3D12Resource* indexBuffer = nullptr;
                UINT64 vertexBytes = 0;
                UINT64 indexBytes = 0;
                D3D12_GPU_DESCRIPTOR_HANDLE texture{};
                D3D12_GPU_DESCRIPTOR_HANDLE waterTable{};
            };
            std::vector<PreparedDraw> prepared;
            prepared.reserve(view.forward.draws.size());
            UINT waterIndex = 0;

            for (const level_forward::Draw& draw : view.forward.draws)
            {
                if (draw.kind != level_forward::Kind::LightPlane && draw.kind != level_forward::Kind::SelfLight &&
                    draw.kind != level_forward::Kind::Vertex &&
                    draw.kind != level_forward::Kind::Water)
                {
                    return E_INVALIDARG;
                }
                const level_wallmark::Draw& geometry = draw.geometry;
                if (geometry.stride != level_forward::kStride ||
                    geometry.uvOffset != level_forward::kUvOffset ||
                    geometry.vertexCount == 0 || geometry.indexCount == 0 ||
                    (geometry.indexCount % 3u) != 0u ||
                    geometry.baseVertex >
                        static_cast<std::uint32_t>(
                            (std::numeric_limits<INT>::max)()))
                {
                    return E_INVALIDARG;
                }

                ID3D12Resource* vertex = nullptr;
                ID3D12Resource* indexBuffer = nullptr;
                UINT64 vertexBytes = 0;
                UINT64 indexBytes = 0;
                hr = levelLookup(false, false, geometry.vb,
                    &vertex, &vertexBytes);
                if (FAILED(hr))
                    return hr;
                hr = levelLookup(false, true, geometry.ib,
                    &indexBuffer, &indexBytes);
                if (FAILED(hr))
                    return hr;
                if (vertex == nullptr || indexBuffer == nullptr ||
                    vertexBytes == 0 || indexBytes == 0 ||
                    vertexBytes > UINT_MAX || indexBytes > UINT_MAX)
                {
                    return E_INVALIDARG;
                }
                const UINT64 vertexEnd =
                    static_cast<UINT64>(geometry.baseVertex) +
                    geometry.vertexCount;
                const UINT64 indexEnd =
                    static_cast<UINT64>(geometry.firstIndex) +
                    geometry.indexCount;
                if (vertexEnd >
                        vertexBytes / geometry.stride ||
                    indexEnd >
                        indexBytes / sizeof(std::uint16_t))
                {
                    return E_INVALIDARG;
                }

                PreparedDraw entry{};
                entry.draw = &draw;
                entry.vertex = vertex;
                entry.indexBuffer = indexBuffer;
                entry.vertexBytes = vertexBytes;
                entry.indexBytes = indexBytes;
                if (draw.kind != level_forward::Kind::Water)
                {
                    ID3D12Resource* image = nullptr;
                    D3D12_SHADER_RESOURCE_VIEW_DESC imageDesc{};
                    D3D12_CPU_DESCRIPTOR_HANDLE imageCpu{};
                    D3D12_GPU_DESCRIPTOR_HANDLE imageGpu{};
                    hr = textureLookup(geometry.image, &image, &imageDesc,
                        &imageCpu, &imageGpu);
                    if (FAILED(hr))
                        return hr;
                    if (image == nullptr || imageCpu.ptr == 0 ||
                        imageGpu.ptr == 0 ||
                        imageDesc.Format == DXGI_FORMAT_UNKNOWN ||
                        imageDesc.ViewDimension !=
                            D3D12_SRV_DIMENSION_TEXTURE2D)
                    {
                        return R5_UNEXPECTED;
                    }
                    const D3D12_RESOURCE_DESC imageResourceDesc =
                        image->GetDesc();
                    if (imageResourceDesc.Dimension !=
                            D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                        imageResourceDesc.DepthOrArraySize != 1 ||
                        imageResourceDesc.MipLevels == 0 ||
                        imageResourceDesc.Format != imageDesc.Format ||
                        (imageResourceDesc.Flags &
                            D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
                    {
                        return R5_UNEXPECTED;
                    }
                    entry.texture = imageGpu;
                }
                else
                {
                    if (!waterPresent || waterIndex >= target.waterCount_ ||
                        !target.heap_ || target.stride_ == 0)
                    {
                        return R5_UNEXPECTED;
                    }
                    D3D12_CPU_DESCRIPTOR_HANDLE base =
                        target.heap_->GetCPUDescriptorHandleForHeapStart();
                    base.ptr += static_cast<SIZE_T>(target.stride_) *
                        static_cast<SIZE_T>(
                            waterIndex * kWaterSrvCount);
                    hr = writeWaterDescriptors(draw, base,
                        target.stride_, position, accum,
                        target.snapshot_.Get(), sky0, sky1, models,
                        view.width, view.height);
                    if (FAILED(hr))
                        return hr;
                    D3D12_GPU_DESCRIPTOR_HANDLE table =
                        target.heap_->GetGPUDescriptorHandleForHeapStart();
                    table.ptr += static_cast<UINT64>(target.stride_) *
                        static_cast<UINT64>(
                            waterIndex * kWaterSrvCount);
                    entry.waterTable = table;
                    ++waterIndex;
                }
                prepared.push_back(entry);
            }
            if (waterIndex != target.waterCount_)
                return R5_UNEXPECTED;

            if (prepared.empty())
                return S_OK;

            const auto bindKind = [&](level_forward::Kind kind)
            {
                const bool water = kind == level_forward::Kind::Water;
                ID3D12DescriptorHeap* heaps[2] = {
                    water ? target.heap_.Get() : srvHeap,
                    samplerHeap,
                };
                list->SetDescriptorHeaps(2, heaps);
                if (water)
                {
                    list->SetGraphicsRootSignature(
                        waterPipeline->root());
                    // -level_water_rain_omit: the rain negative, dry water in rain.
                    static const bool omitRain = r5_diag_gate::has("-level_water_rain_omit");
                    list->SetPipelineState(waterPipeline->pso(view.lighting.rain > 0.0f && !omitRain));
                    list->SetGraphicsRootConstantBufferView(0,
                        waterUpload.gpu);
                }
                else
                {
                    list->SetGraphicsRootSignature(root_.Get());
                    list->SetPipelineState(kind == level_forward::Kind::LightPlane ? plane_.Get() :
                        kind == level_forward::Kind::SelfLight ? preserve_.Get() : pso_.Get());
                    auto words = constants;
                    if (kind == level_forward::Kind::LightPlane)
                        std::memcpy(&words.flags[1], view.wallmarks.eye, 3 * sizeof(float));
                    list->SetGraphicsRoot32BitConstants(0, kRootWords, &words, 0);
                }
                list->SetGraphicsRootDescriptorTable(2, samplerTable);
            };
            auto boundKind = prepared.front().draw->kind;
            bindKind(boundKind);
            list->RSSetViewports(1, &viewport);
            list->RSSetScissorRects(1, &scissor);
            list->IASetPrimitiveTopology(
                D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            list->OMSetRenderTargets(1, &sceneRtv, FALSE, &cameraDsv);

            for (const PreparedDraw& entry : prepared)
            {
                const level_forward::Draw& draw = *entry.draw;
                if (draw.kind != boundKind)
                {
                    bindKind(draw.kind);
                    boundKind = draw.kind;
                }
                D3D12_VERTEX_BUFFER_VIEW vb{};
                vb.BufferLocation = entry.vertex->GetGPUVirtualAddress();
                vb.SizeInBytes = static_cast<UINT>(entry.vertexBytes);
                vb.StrideInBytes = draw.geometry.stride;
                D3D12_INDEX_BUFFER_VIEW ib{};
                ib.BufferLocation =
                    entry.indexBuffer->GetGPUVirtualAddress();
                ib.SizeInBytes = static_cast<UINT>(entry.indexBytes);
                ib.Format = DXGI_FORMAT_R16_UINT;
                list->SetGraphicsRootDescriptorTable(1,
                    draw.kind == level_forward::Kind::Water ? entry.waterTable : entry.texture);
                list->IASetVertexBuffers(0, 1, &vb);
                list->IASetIndexBuffer(&ib);
                list->DrawIndexedInstanced(draw.geometry.indexCount, 1,
                    draw.geometry.firstIndex,
                    static_cast<INT>(draw.geometry.baseVertex), 0);
                target.issued_.push_back(draw);
            }
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            return E_OUTOFMEMORY;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    static bool verifyReceipt(const Target& target,
        const level_forward::Stream& stream) noexcept
    {
        if (!stream.active)
            return false;
        try
        {
            if (!level_forward::validateMaterials(stream,
                    level_catalog::instance(),
                    level_texture::instance(), false))
            {
                return false;
            }
        }
        catch (...)
        {
            return false;
        }
        if (!target.prepared() ||
            target.generation() != stream.generation)
        {
            return false;
        }
        const std::vector<level_forward::Draw>& rows = target.issued();
        if (rows.size() != stream.draws.size())
            return false;
        for (std::size_t index = 0; index < stream.draws.size(); ++index)
        {
            if (!sameDraw(rows[index], stream.draws[index]))
                return false;
        }
        return true;
    }

    static std::string receipt(const Target& target)
    {
        std::string bytes;
        bytes.reserve(target.issued().size() * kReceiptRowBytes);
        for (const level_forward::Draw& draw : target.issued())
        {
            const level_wallmark::Draw& geometry = draw.geometry;
            const std::uint32_t row[kReceiptWords] = {
                geometry.ordinal,
                static_cast<std::uint32_t>(draw.kind),
                geometry.visual,
                geometry.material,
                geometry.vb,
                geometry.ib,
                geometry.stride,
                geometry.baseVertex,
                geometry.vertexCount,
                geometry.firstIndex,
                geometry.indexCount,
                geometry.image,
                geometry.uvOffset,
                static_cast<std::uint32_t>(geometry.lod),
            };
            for (std::uint32_t word : row)
                appendLe32(bytes, word);
        }
        return bytes;
    }

    void reset() noexcept
    {
        plane_.Reset();
        preserve_.Reset();
        pso_.Reset();
        root_.Reset();
        vs_.Reset();
        ps_.Reset();
        device_ = nullptr;
        ready_ = false;
    }

private:
    static bool fogPlane(const level_view::View& view,
        float out[4]) noexcept
    {
        const float fogNear = view.atmosphere.fogNear;
        const float fogFar = view.atmosphere.fogFar;
        if (!std::isfinite(fogNear) || !std::isfinite(fogFar) ||
            fogNear < 0.0f || !(fogFar > fogNear))
        {
            return false;
        }
        for (float value : view.viewProjection)
            if (!std::isfinite(value))
                return false;
        const float* const m = view.viewProjection;
        float px = -(m[3] + m[2]);
        float py = -(m[7] + m[6]);
        float pz = -(m[11] + m[10]);
        float pw = -(m[15] + m[14]);
        if (!std::isfinite(px) || !std::isfinite(py) ||
            !std::isfinite(pz) || !std::isfinite(pw))
        {
            return false;
        }
        const float length2 = px * px + py * py + pz * pz;
        if (!std::isfinite(length2) || !(length2 > 0.0f))
            return false;
        const float denominator = -1.0f / std::sqrt(length2);
        if (!std::isfinite(denominator))
            return false;
        px *= denominator;
        py *= denominator;
        pz *= denominator;
        pw *= denominator;
        const float A = fogNear;
        const float range = fogFar - A;
        if (!std::isfinite(range) || !(range > 0.0f))
            return false;
        const float B = 1.0f / range;
        if (!std::isfinite(B))
            return false;
        const float result[4] = {
            -px * B, -py * B, -pz * B, 1.0f - (pw - A) * B,
        };
        for (float value : result)
            if (!std::isfinite(value))
                return false;
        for (std::size_t i = 0; i < 4; ++i)
            out[i] = result[i];
        return true;
    }

    HRESULT writeWaterDescriptors(const level_forward::Draw& draw,
        D3D12_CPU_DESCRIPTOR_HANDLE base, UINT stride,
        ID3D12Resource* position, ID3D12Resource* accum,
        ID3D12Resource* snapshot, ID3D12Resource* sky0,
        ID3D12Resource* sky1, const ModelCache* models, UINT width,
        UINT height)
    {
        if (device_ == nullptr || stride == 0 || position == nullptr ||
            accum == nullptr || snapshot == nullptr || sky0 == nullptr ||
            sky1 == nullptr || models == nullptr)
        {
            return E_INVALIDARG;
        }
        const auto at = [&](UINT index)
        {
            D3D12_CPU_DESCRIPTOR_HANDLE handle = base;
            handle.ptr += static_cast<SIZE_T>(stride) *
                static_cast<SIZE_T>(index);
            return handle;
        };
        const auto create2d = [&](ID3D12Resource* resource,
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
            device_->CreateShaderResourceView(resource, &view, dst);
        };
        const auto createCube = [&](ID3D12Resource* resource,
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
            device_->CreateShaderResourceView(resource, &view, dst);
        };

        // t0 base: explicit SRV from the borrowed level texture resource
        // and its lookup descriptor, never CopyDescriptors from a
        // shader-visible CPU handle.
        ID3D12Resource* baseResource = nullptr;
        D3D12_SHADER_RESOURCE_VIEW_DESC baseDesc{};
        D3D12_CPU_DESCRIPTOR_HANDLE baseCpu{};
        D3D12_GPU_DESCRIPTOR_HANDLE baseGpu{};
        HRESULT hr = textureLookup(draw.geometry.image, &baseResource,
            &baseDesc, &baseCpu, &baseGpu);
        if (FAILED(hr))
            return hr;
        if (baseResource == nullptr || baseCpu.ptr == 0 ||
            baseGpu.ptr == 0 ||
            baseDesc.Format == DXGI_FORMAT_UNKNOWN ||
            baseDesc.ViewDimension != D3D12_SRV_DIMENSION_TEXTURE2D)
        {
            return R5_UNEXPECTED;
        }
        const D3D12_RESOURCE_DESC baseRd = baseResource->GetDesc();
        if (baseRd.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
            baseRd.DepthOrArraySize != 1 || baseRd.MipLevels == 0 ||
            baseRd.Format != baseDesc.Format ||
            (baseRd.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
        {
            return R5_UNEXPECTED;
        }
        create2d(baseResource, baseDesc.Format, baseRd.MipLevels, at(0));

        // t1 Position.z view depth, t2 Accum.r, t3 pre-forward Lit scene
        // snapshot: existing RGBA16F planes/snapshot, sampled as-is.
        const auto validPlane = [&](ID3D12Resource* resource) noexcept
        {
            const D3D12_RESOURCE_DESC desc = resource->GetDesc();
            return desc.Dimension ==
                    D3D12_RESOURCE_DIMENSION_TEXTURE2D &&
                desc.Width == width && desc.Height == height &&
                desc.DepthOrArraySize == 1 && desc.MipLevels == 1 &&
                desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT &&
                desc.SampleDesc.Count == 1 &&
                desc.SampleDesc.Quality == 0 &&
                !(desc.Flags &
                    D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE);
        };
        if (!validPlane(position) || !validPlane(accum) ||
            !validPlane(snapshot))
        {
            return E_INVALIDARG;
        }
        create2d(position, DXGI_FORMAT_R16G16B16A16_FLOAT, 1, at(1));
        create2d(accum, DXGI_FORMAT_R16G16B16A16_FLOAT, 1, at(2));
        create2d(snapshot, DXGI_FORMAT_R16G16B16A16_FLOAT, 1, at(3));

        // t4/t5 sky cubes.
        const auto validCube = [](ID3D12Resource* resource) noexcept
        {
            const D3D12_RESOURCE_DESC desc = resource->GetDesc();
            return desc.Dimension ==
                    D3D12_RESOURCE_DIMENSION_TEXTURE2D &&
                desc.Width != 0 && desc.Width == desc.Height &&
                desc.DepthOrArraySize == 6 && desc.MipLevels > 0 &&
                desc.Format != DXGI_FORMAT_UNKNOWN &&
                desc.SampleDesc.Count == 1 &&
                desc.SampleDesc.Quality == 0 &&
                !(desc.Flags &
                    D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE);
        };
        if (!validCube(sky0) || !validCube(sky1))
            return E_INVALIDARG;
        createCube(sky0, sky0->GetDesc().Format,
            sky0->GetDesc().MipLevels, at(4));
        createCube(sky1, sky1->GetDesc().Format,
            sky1->GetDesc().MipLevels, at(5));

        // t6 normal, t7 blue noise, t8 rain (reserved, still genuinely
        // bound), t9 caustics: explicit all-mip SRVs over ModelCache
        // borrowed resources.
        for (UINT slot = 0; slot < 4; ++slot)
        {
            const auto& source = draw.waterImages[slot];
            if (!source)
                return E_INVALIDARG;
            ID3D12Resource* resource = nullptr;
            hr = models->borrow(source.get(), &resource);
            if (FAILED(hr))
                return hr;
            if (resource == nullptr)
                return R5_UNEXPECTED;
            const D3D12_RESOURCE_DESC desc = resource->GetDesc();
            if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                desc.DepthOrArraySize != 1 || desc.MipLevels == 0 ||
                desc.Format == DXGI_FORMAT_UNKNOWN ||
                (desc.Flags &
                    D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE))
            {
                return R5_UNEXPECTED;
            }
            create2d(resource, desc.Format, desc.MipLevels,
                at(6 + slot));
        }
        return S_OK;
    }

    static bool sameDraw(const level_forward::Draw& a,
        const level_forward::Draw& b) noexcept
    {
        const level_wallmark::Draw& x = a.geometry;
        const level_wallmark::Draw& y = b.geometry;
        if (a.kind != b.kind)
            return false;
        if (a.kind != level_forward::Kind::LightPlane && a.kind != level_forward::Kind::SelfLight &&
            a.kind != level_forward::Kind::Vertex &&
            a.kind != level_forward::Kind::Water)
        {
            return false;
        }
        for (std::size_t i = 0; i < a.waterImages.size(); ++i)
        {
            if (a.waterImages[i].get() != b.waterImages[i].get())
                return false;
        }
        return x.ordinal == y.ordinal && x.visual == y.visual &&
            x.material == y.material && x.vb == y.vb && x.ib == y.ib &&
            x.stride == y.stride && x.baseVertex == y.baseVertex &&
            x.vertexCount == y.vertexCount &&
            x.firstIndex == y.firstIndex && x.indexCount == y.indexCount &&
            x.image == y.image && x.uvOffset == y.uvOffset &&
            x.distance2 == y.distance2 && x.lod == y.lod;
    }

    static void appendLe32(std::string& bytes, std::uint32_t value)
    {
        for (unsigned shift = 0; shift < 32; shift += 8)
        {
            bytes.push_back(static_cast<char>(
                (value >> shift) & 0xffu));
        }
    }

    HRESULT fail(HRESULT hr) noexcept
    {
        reset();
        return FAILED(hr) ? hr : E_FAIL;
    }

    static HRESULT compileStage(const char* entry, const char* profile,
        Microsoft::WRL::ComPtr<ID3DBlob>& out)
    {
        constexpr UINT flags = D3DCOMPILE_ENABLE_STRICTNESS |
            D3DCOMPILE_OPTIMIZATION_LEVEL3 |
            D3DCOMPILE_WARNINGS_ARE_ERRORS;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        const HRESULT hr = r5_shader::compile(level_forward_shader::source,
            sizeof(level_forward_shader::source) - 1,
            "level_forward_shader.h", nullptr, nullptr, entry, profile,
            flags, 0, &out, &errors);
        if (FAILED(hr) || !out || out->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        return S_OK;
    }

    static bool hasSemantic(ID3D12ShaderReflection* reflection,
        bool input, const char* semantic, UINT semanticIndex) noexcept
    {
        if (reflection == nullptr || semantic == nullptr)
            return false;
        D3D12_SHADER_DESC shader{};
        if (FAILED(reflection->GetDesc(&shader)))
            return false;
        const UINT count = input ? shader.InputParameters
                                 : shader.OutputParameters;
        for (UINT i = 0; i < count; ++i)
        {
            D3D12_SIGNATURE_PARAMETER_DESC param{};
            const HRESULT hr = input
                ? reflection->GetInputParameterDesc(i, &param)
                : reflection->GetOutputParameterDesc(i, &param);
            if (FAILED(hr) || param.SemanticName == nullptr)
                return false;
            if (std::strcmp(param.SemanticName, semantic) == 0 &&
                param.SemanticIndex == semanticIndex)
            {
                return true;
            }
        }
        return false;
    }

    static bool singleTarget0(
        ID3D12ShaderReflection* reflection) noexcept
    {
        if (reflection == nullptr)
            return false;
        D3D12_SHADER_DESC shader{};
        if (FAILED(reflection->GetDesc(&shader)))
            return false;
        if (shader.OutputParameters != 1)
            return false;
        D3D12_SIGNATURE_PARAMETER_DESC param{};
        if (FAILED(reflection->GetOutputParameterDesc(0, &param)) ||
            param.SemanticName == nullptr)
        {
            return false;
        }
        return std::strcmp(param.SemanticName, "SV_Target") == 0 &&
            param.SemanticIndex == 0 && param.Register == 0;
    }

    static HRESULT checkForwardBuffer(
        ID3D12ShaderReflection* reflection, bool requireAllVariables)
    {
        ID3D12ShaderReflectionConstantBuffer* buffer =
            reflection->GetConstantBufferByName("ForwardConstants");
        if (buffer == nullptr)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        D3D12_SHADER_BUFFER_DESC bufferDesc{};
        if (FAILED(buffer->GetDesc(&bufferDesc)) ||
            bufferDesc.Size != sizeof(level_forward_shader::Constants))
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        if (requireAllVariables)
        {
            if (bufferDesc.Variables != 8u)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            static const char* const names[8] = {
                "viewProjection", "ambient", "hemi", "sunDirection",
                "sunColor", "fogPlane", "fogColor", "flags",
            };
            static const UINT offsets[8] = {
                0, 64, 80, 96, 112, 128, 144, 160,
            };
            static const UINT sizes[8] = {
                64, 16, 16, 16, 16, 16, 16, 16,
            };
            for (UINT i = 0; i < 8; ++i)
            {
                ID3D12ShaderReflectionVariable* variable =
                    buffer->GetVariableByName(names[i]);
                if (variable == nullptr)
                    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
                D3D12_SHADER_VARIABLE_DESC variableDesc{};
                if (FAILED(variable->GetDesc(&variableDesc)) ||
                    variableDesc.StartOffset != offsets[i] ||
                    variableDesc.Size != sizes[i])
                {
                    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
                }
            }
        }
        else
        {
            ID3D12ShaderReflectionVariable* variable =
                buffer->GetVariableByName("fogColor");
            if (variable == nullptr)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            D3D12_SHADER_VARIABLE_DESC variableDesc{};
            if (FAILED(variable->GetDesc(&variableDesc)) ||
                variableDesc.StartOffset != 144u ||
                variableDesc.Size != 16u)
            {
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            }
        }
        return S_OK;
    }

    static HRESULT reflectVertex(ID3DBlob* code)
    {
        if (code == nullptr)
            return E_INVALIDARG;
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> reflection;
        HRESULT hr = D3DReflect(code->GetBufferPointer(),
            code->GetBufferSize(), IID_PPV_ARGS(&reflection));
        if (FAILED(hr) || !reflection)
            return FAILED(hr) ? hr : E_FAIL;
        D3D12_SHADER_DESC shader{};
        hr = reflection->GetDesc(&shader);
        if (FAILED(hr) || ((shader.Version >> 16) & 0xFFFFu) != 1u ||
            ((shader.Version >> 4) & 0xFu) != 5u ||
            (shader.Version & 0xFu) != 0u ||
            shader.ConstantBuffers != 1u || shader.BoundResources != 1u)
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        D3D12_SHADER_INPUT_BIND_DESC bind{};
        hr = reflection->GetResourceBindingDesc(0, &bind);
        if (FAILED(hr) || bind.Type != D3D_SIT_CBUFFER ||
            bind.BindPoint != 0u || bind.BindCount != 1u ||
            bind.Space != 0u || bind.Name == nullptr ||
            std::strcmp(bind.Name, "ForwardConstants") != 0)
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        hr = checkForwardBuffer(reflection.Get(), true);
        if (FAILED(hr))
            return hr;
        if (!hasSemantic(reflection.Get(), true, "POSITION", 0) ||
            !hasSemantic(reflection.Get(), true, "NORMAL", 0) ||
            !hasSemantic(reflection.Get(), true, "TANGENT", 0) ||
            !hasSemantic(reflection.Get(), true, "BINORMAL", 0) ||
            !hasSemantic(reflection.Get(), true, "COLOR", 0) ||
            !hasSemantic(reflection.Get(), true, "TEXCOORD", 0) ||
            !hasSemantic(reflection.Get(), false, "SV_Position", 0))
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        return S_OK;
    }

    static HRESULT reflectPixel(ID3DBlob* code)
    {
        if (code == nullptr)
            return E_INVALIDARG;
        Microsoft::WRL::ComPtr<ID3D12ShaderReflection> reflection;
        HRESULT hr = D3DReflect(code->GetBufferPointer(),
            code->GetBufferSize(), IID_PPV_ARGS(&reflection));
        if (FAILED(hr) || !reflection)
            return FAILED(hr) ? hr : E_FAIL;
        D3D12_SHADER_DESC shader{};
        hr = reflection->GetDesc(&shader);
        if (FAILED(hr) || ((shader.Version >> 16) & 0xFFFFu) != 0u ||
            ((shader.Version >> 4) & 0xFu) != 5u ||
            (shader.Version & 0xFu) != 0u ||
            shader.ConstantBuffers != 1u || shader.BoundResources != 3u ||
            !singleTarget0(reflection.Get()))
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        bool cbuffer = false;
        bool texture = false;
        bool sampler = false;
        for (UINT i = 0; i < shader.BoundResources; ++i)
        {
            D3D12_SHADER_INPUT_BIND_DESC bind{};
            hr = reflection->GetResourceBindingDesc(i, &bind);
            if (FAILED(hr) || bind.BindCount != 1u || bind.Space != 0u)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            if (bind.Type == D3D_SIT_CBUFFER && bind.BindPoint == 0u &&
                bind.Name != nullptr &&
                std::strcmp(bind.Name, "ForwardConstants") == 0)
            {
                cbuffer = true;
            }
            else if (bind.Type == D3D_SIT_TEXTURE &&
                bind.BindPoint == 0u &&
                bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D)
            {
                texture = true;
            }
            else if (bind.Type == D3D_SIT_SAMPLER &&
                bind.BindPoint == 0u &&
                bind.Dimension == D3D_SRV_DIMENSION_UNKNOWN)
            {
                sampler = true;
            }
            else
            {
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            }
        }
        if (!cbuffer || !texture || !sampler)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        hr = checkForwardBuffer(reflection.Get(), false);
        if (FAILED(hr))
            return hr;
        if (!hasSemantic(reflection.Get(), true, "TEXCOORD", 0) ||
            !hasSemantic(reflection.Get(), true, "COLOR", 0) ||
            !hasSemantic(reflection.Get(), true, "TEXCOORD", 1))
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        return S_OK;
    }

    HRESULT createRoot(ID3D12Device* device)
    {
        D3D12_ROOT_PARAMETER params[3]{};
        params[0].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.ShaderRegister = 0;
        params[0].Constants.RegisterSpace = 0;
        params[0].Constants.Num32BitValues = kRootWords;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

        D3D12_DESCRIPTOR_RANGE srvRange{};
        srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srvRange.NumDescriptors = 1;
        srvRange.BaseShaderRegister = 0;
        srvRange.RegisterSpace = 0;
        srvRange.OffsetInDescriptorsFromTableStart = 0;
        params[1].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &srvRange;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_DESCRIPTOR_RANGE samplerRange{};
        samplerRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
        samplerRange.NumDescriptors = 1;
        samplerRange.BaseShaderRegister = 0;
        samplerRange.RegisterSpace = 0;
        samplerRange.OffsetInDescriptorsFromTableStart = 0;
        params[2].ParameterType =
            D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[2].DescriptorTable.NumDescriptorRanges = 1;
        params[2].DescriptorTable.pDescriptorRanges = &samplerRange;
        params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters = 3;
        desc.pParameters = params;
        desc.NumStaticSamplers = 0;
        desc.pStaticSamplers = nullptr;
        desc.Flags =
            D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
            D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;
        Microsoft::WRL::ComPtr<ID3DBlob> blob;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        HRESULT hr = D3D12SerializeRootSignature(&desc,
            D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors);
        if (FAILED(hr) || !blob || blob->GetBufferSize() == 0)
            return FAILED(hr) ? hr : E_FAIL;
        hr = device->CreateRootSignature(0, blob->GetBufferPointer(),
            blob->GetBufferSize(), IID_PPV_ARGS(&root_));
        return FAILED(hr) || !root_
            ? (FAILED(hr) ? hr : E_FAIL) : S_OK;
    }

    HRESULT createPso(ID3D12Device* device, ID3DBlob* vs,
        ID3DBlob* ps, level_forward::Kind kind, Microsoft::WRL::ComPtr<ID3D12PipelineState>& output)
    {
        static const D3D12_INPUT_ELEMENT_DESC input[] = {
            { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TANGENT", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "BINORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 24,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
            { "TEXCOORD", 0, DXGI_FORMAT_R16G16_SINT, 0, 28,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
        };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root_.Get();
        desc.VS.pShaderBytecode = vs->GetBufferPointer();
        desc.VS.BytecodeLength = vs->GetBufferSize();
        desc.PS.pShaderBytecode = ps->GetBufferPointer();
        desc.PS.BytecodeLength = ps->GetBufferSize();
        desc.InputLayout.pInputElementDescs = input;
        desc.InputLayout.NumElements =
            static_cast<UINT>(sizeof(input) / sizeof(input[0]));
        desc.BlendState.AlphaToCoverageEnable = FALSE;
        desc.BlendState.IndependentBlendEnable = FALSE;
        for (int i = 0; i < 8; ++i)
        {
            desc.BlendState.RenderTarget[i].BlendEnable = FALSE;
            desc.BlendState.RenderTarget[i].LogicOpEnable = FALSE;
            desc.BlendState.RenderTarget[i].SrcBlend = D3D12_BLEND_ONE;
            desc.BlendState.RenderTarget[i].DestBlend = D3D12_BLEND_ZERO;
            desc.BlendState.RenderTarget[i].BlendOp =
                D3D12_BLEND_OP_ADD;
            desc.BlendState.RenderTarget[i].SrcBlendAlpha =
                D3D12_BLEND_ONE;
            desc.BlendState.RenderTarget[i].DestBlendAlpha =
                D3D12_BLEND_ZERO;
            desc.BlendState.RenderTarget[i].BlendOpAlpha =
                D3D12_BLEND_OP_ADD;
            desc.BlendState.RenderTarget[i].LogicOp =
                D3D12_LOGIC_OP_NOOP;
            desc.BlendState.RenderTarget[i].RenderTargetWriteMask =
                D3D12_COLOR_WRITE_ENABLE_ALL;
        }
        D3D12_RENDER_TARGET_BLEND_DESC& blend =
            desc.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        blend.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        blend.BlendOp = D3D12_BLEND_OP_ADD;
        blend.SrcBlendAlpha = D3D12_BLEND_SRC_ALPHA;
        blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        blend.LogicOpEnable = FALSE;
        blend.LogicOp = D3D12_LOGIC_OP_NOOP;
        blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
        desc.RasterizerState.FrontCounterClockwise = FALSE;
        desc.RasterizerState.DepthBias = 0;
        desc.RasterizerState.DepthBiasClamp = 0.0f;
        desc.RasterizerState.SlopeScaledDepthBias = 0.0f;
        desc.RasterizerState.DepthClipEnable = TRUE;
        desc.RasterizerState.MultisampleEnable = FALSE;
        desc.RasterizerState.AntialiasedLineEnable = FALSE;
        desc.RasterizerState.ForcedSampleCount = 0;
        desc.RasterizerState.ConservativeRaster =
            D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
        desc.DepthStencilState.DepthEnable = TRUE;
        desc.DepthStencilState.DepthWriteMask =
            D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthStencilState.DepthFunc =
            D3D12_COMPARISON_FUNC_LESS_EQUAL;
        desc.DepthStencilState.StencilEnable = FALSE;
        desc.DepthStencilState.StencilReadMask =
            D3D12_DEFAULT_STENCIL_READ_MASK;
        desc.DepthStencilState.StencilWriteMask =
            D3D12_DEFAULT_STENCIL_WRITE_MASK;
        desc.DepthStencilState.FrontFace.StencilFailOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilDepthFailOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilPassOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.FrontFace.StencilFunc =
            D3D12_COMPARISON_FUNC_ALWAYS;
        desc.DepthStencilState.BackFace.StencilFailOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.BackFace.StencilDepthFailOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.BackFace.StencilPassOp =
            D3D12_STENCIL_OP_KEEP;
        desc.DepthStencilState.BackFace.StencilFunc =
            D3D12_COMPARISON_FUNC_ALWAYS;
        desc.IBStripCutValue =
            D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        desc.PrimitiveTopologyType =
            D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        desc.SampleDesc.Count = 1;
        desc.SampleDesc.Quality = 0;
        if (kind == level_forward::Kind::LightPlane || kind == level_forward::Kind::SelfLight)
            blend.DestBlend = blend.DestBlendAlpha = D3D12_BLEND_ONE;
        if (kind == level_forward::Kind::SelfLight)
        {
            blend.SrcBlend = blend.SrcBlendAlpha = D3D12_BLEND_ZERO;
            desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
            desc.InputLayout.NumElements = 1;
        }
        const HRESULT hr = r5_shader::graphicsPipeline(device,
            &desc, IID_PPV_ARGS(&output));
        return FAILED(hr) || !output
            ? (FAILED(hr) ? hr : E_FAIL) : S_OK;
    }

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> pso_, plane_, preserve_;
    Microsoft::WRL::ComPtr<ID3DBlob> vs_;
    Microsoft::WRL::ComPtr<ID3DBlob> ps_;
    ID3D12Device* device_ = nullptr;
    bool ready_ = false;
};

} // namespace r5::native
