#pragma once

// r5_native_distortion.h - N7 M4 native distortion mask, capture and combine.
//
// Author - DeepSeek V4.1 Flash (OpenCode, T3 Code).
//
// Standalone header-only unit. No PCH, no engine includes - only the Windows
// SDK, WRL and the C++ standard library. C++20, NOMINMAX, namespace r5::native.
// CPU-recorded D3D12 work only; no waits, no CPU or GPU readbacks recorded
// here, no exceptions escape.
//
// One shared DistortionPass owns the combine root signature, compiled strict
// O3 shaders and PSO. One DistortionTarget is embedded per retired frame-slot
// AND target/view in r5_native_live.h. It owns a dedicated full-size
// RGBA8_UNORM mask (cleared to 127,127,0,127), a separate full-size RGBA16F
// scratch, their dedicated RTV/SRV descriptor heaps (mask/position/scene/
// scratch SRVs), and a tight RGBA8 readback for sampled .distort.raw output.
// Resources and descriptors are created/released only at retired slot reuse
// or idle reset(); failed recording never releases anything and never reuses
// descriptors while in flight. prepare()/ensure() invalidate prior capture
// state so read() rejects stale data. capture() records mask RT -> COPY_SOURCE
// -> RT with the same fence/rollback contract as FxCapture.
//
// Combine contract: Scene enters and exits D3D12_RESOURCE_STATE_RENDER_TARGET,
// Position is already PIXEL_SHADER_RESOURCE, camera depth stays DEPTH_WRITE.
// The mask is transitioned RT -> PIXEL_SHADER_RESOURCE and back to RT; scratch
// renders as RT, copies as COPY_SOURCE into Scene as COPY_DEST, then both
// return to RENDER_TARGET. Exact R4 combine math: point CLAMP mip0 sampler,
// uv = SV_Position.xy / dims (pixel centers), offset = (mask.xy - 127/255) *
// 0.05, center = uv + offset, fall back to uv when Position(center).z <
// Position(uv).z, then Scene(center) copied through all channels with no gamma,
// saturate, clipping at 1 or alpha change. When no distortion was issued the
// caller skips combine, leaving Scene bit-exact.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

#include "r5_native_fail.h"
#include "../../Include/r5_shader.h"

namespace r5::native
{

namespace distortion_shader
{

inline constexpr char source[] = R"(
cbuffer DistortionConstants : register(b0)
{
    uint2 dimensions;
    uint2 padding;
};

Texture2D<float4> distortionMask : register(t0);
Texture2D<float4> positionData : register(t1);
Texture2D<float4> sceneData : register(t2);
SamplerState pointClamp : register(s0);

struct VSOutput
{
    float4 position : SV_Position;
};

VSOutput VSMain(uint vertexId : SV_VertexID)
{
    VSOutput output;
    float2 corner = float2((vertexId << 1) & 2u, vertexId & 2u);
    output.position = float4(
        corner.x * 2.0f - 1.0f, 1.0f - corner.y * 2.0f, 0.0f, 1.0f);
    return output;
}

float4 PSCombine(float4 position : SV_Position) : SV_Target0
{
    float2 dimensionsF = float2(dimensions.x, dimensions.y);
    float2 uv = position.xy / dimensionsF;
    float4 mask = distortionMask.SampleLevel(pointClamp, uv, 0);
    float2 offset = (mask.xy - (127.0f / 255.0f)) * 0.05f;
    float2 center = uv + offset;
    float depth = positionData.SampleLevel(pointClamp, uv, 0).z;
    float depthAtCenter = positionData.SampleLevel(pointClamp, center, 0).z;
    if (depthAtCenter < depth)
        center = uv;
    return sceneData.SampleLevel(pointClamp, center, 0);
}
)";

} // namespace distortion_shader

// R4's neutral distortion value. Resource creation and clearMask use the same
// bytes so the optimized clear value cannot diverge (D3D12 ID820).
inline constexpr float kDistortionMaskClear[4] = {
    127.0f / 255.0f, 127.0f / 255.0f, 0.0f, 127.0f / 255.0f,
};

class DistortionPass
{
public:
    static constexpr UINT kMaxDimension = 16384;
    static constexpr UINT64 kMaxPixels = 33554432;
    static constexpr UINT64 kMaxReadbackBytes =
        128ull * 1024ull * 1024ull + 256ull * 16384ull;
    static constexpr UINT kSrvCount = 4; // mask, position, scene, scratch
    static constexpr UINT kRtvCount = 2; // mask, scratch
    static constexpr UINT kMaskSrv = 0;
    static constexpr UINT kPositionSrv = 1;
    static constexpr UINT kSceneSrv = 2;
    static constexpr UINT kScratchSrv = 3;
    static constexpr UINT kMaskRtv = 0;
    static constexpr UINT kScratchRtv = 1;

    class Target
    {
    public:
        Target() = default;
        Target(const Target&) = delete;
        Target& operator=(const Target&) = delete;
        Target(Target&& other) noexcept
        {
            *this = std::move(other);
        }
        Target& operator=(Target&& other) noexcept
        {
            if (this != &other)
            {
                reset();
                mask_ = std::move(other.mask_);
                scratch_ = std::move(other.scratch_);
                readback_ = std::move(other.readback_);
                rtvHeap_ = std::move(other.rtvHeap_);
                srvHeap_ = std::move(other.srvHeap_);
                rtvStride_ = other.rtvStride_;
                srvStride_ = other.srvStride_;
                maskFootprint_ = other.maskFootprint_;
                readbackBytes_ = other.readbackBytes_;
                width_ = other.width_;
                height_ = other.height_;
                device_ = other.device_;
                scene_ = other.scene_;
                position_ = other.position_;
                sized_ = other.sized_;
                sampled_ = other.sampled_;
                captured_ = other.captured_;
                other.reset();
            }
            return *this;
        }
        ~Target() = default;

        // Validates device, exact extent and Scene/Position descriptors. On
        // same-size reuse keeps resources/descriptors and only refreshes
        // sampled/capture state; resize or descriptor-set change rebuilds at
        // retired slot reuse. Any call invalidates the previous capture.
        HRESULT ensure(ID3D12Device* device, UINT width, UINT height,
            ID3D12Resource* scene, ID3D12Resource* position,
            bool sampled) noexcept
        {
            captured_ = false;
            sampled_ = false;
            if (device == nullptr || scene == nullptr || position == nullptr)
                return E_INVALIDARG;
            if (device_ != nullptr && device_ != device)
                return R5_UNEXPECTED;
            if (width == 0 || height == 0 || width > kMaxDimension ||
                height > kMaxDimension)
            {
                return E_INVALIDARG;
            }
            const UINT64 pixels =
                static_cast<UINT64>(width) * static_cast<UINT64>(height);
            if (pixels == 0 || pixels > kMaxPixels)
                return E_INVALIDARG;
            if (!validSceneTexture(scene, width, height))
                return E_INVALIDARG;
            if (!validPositionTexture(position, width, height))
                return E_INVALIDARG;

            if (sized_ && width_ == width && height_ == height &&
                mask_ && scratch_ && rtvHeap_ && srvHeap_ &&
                scene_ == scene && position_ == position)
            {
                if (!validOwned())
                {
                    captured_ = false;
                    sampled_ = false;
                    return R5_UNEXPECTED;
                }
                device_ = device;
                sampled_ = sampled;
                if (sampled)
                {
                    const HRESULT hr = ensureReadback(device);
                    if (FAILED(hr))
                    {
                        sampled_ = false;
                        return hr;
                    }
                }
                return S_OK;
            }

            releaseResources();
            const HRESULT hr = createResources(device, width, height,
                scene, position);
            if (FAILED(hr))
            {
                releaseResources();
                return hr;
            }
            width_ = width;
            height_ = height;
            scene_ = scene;
            position_ = position;
            sized_ = true;
            sampled_ = sampled;
            device_ = device;
            if (sampled)
            {
                const HRESULT readbackHr = ensureReadback(device);
                if (FAILED(readbackHr))
                {
                    sampled_ = false;
                    return readbackHr;
                }
            }
            return S_OK;
        }

        // Stale invalidation without releasing retained retired resources.
        void invalidate() noexcept
        {
            captured_ = false;
            sampled_ = false;
            scene_ = nullptr;
            position_ = nullptr;
        }

        // Releases everything; call only while the queue is idle for this
        // instance (retired slot teardown/reset).
        void reset() noexcept
        {
            releaseResources();
            device_ = nullptr;
            sampled_ = false;
            captured_ = false;
        }

        bool sampled() const noexcept { return sampled_; }
        UINT width() const noexcept { return width_; }
        UINT height() const noexcept { return height_; }
        ID3D12Device* device() const noexcept { return device_; }
        ID3D12Resource* maskTexture() const noexcept { return mask_.Get(); }
        ID3D12Resource* scratchTexture() const noexcept
        {
            return scratch_.Get();
        }
        ID3D12Resource* readbackResource() const noexcept
        {
            return readback_.Get();
        }
        ID3D12DescriptorHeap* srvHeap() const noexcept
        {
            return srvHeap_.Get();
        }

        D3D12_CPU_DESCRIPTOR_HANDLE maskRtv() const noexcept
        {
            return rtv(kMaskRtv);
        }

        D3D12_CPU_DESCRIPTOR_HANDLE scratchRtv() const noexcept
        {
            return rtv(kScratchRtv);
        }

        D3D12_GPU_DESCRIPTOR_HANDLE srv(UINT index) const noexcept
        {
            if (index >= kSrvCount || !srvHeap_ || srvStride_ == 0)
                return D3D12_GPU_DESCRIPTOR_HANDLE{};
            D3D12_GPU_DESCRIPTOR_HANDLE handle =
                srvHeap_->GetGPUDescriptorHandleForHeapStart();
            handle.ptr += static_cast<UINT64>(index) * srvStride_;
            return handle;
        }

        // Captures the mask into the tight RGBA8 readback: RT -> COPY_SOURCE
        // -> Restore RT. Same contract as FxCapture: no release on failure,
        // stale invalidation on any error, only valid on sampled targets.
        HRESULT captureMask(ID3D12GraphicsCommandList* list) noexcept
        {
            captured_ = false;
            if (list == nullptr || device_ == nullptr || !sized_ ||
                width_ == 0 || height_ == 0)
            {
                return E_INVALIDARG;
            }
            if (!sampled_ || !mask_ || !readback_ ||
                readbackBytes_ == 0 || readbackBytes_ > kMaxReadbackBytes ||
                readbackBytes_ > std::numeric_limits<SIZE_T>::max())
            {
                return R5_UNEXPECTED;
            }
            if (!validOwned() || !validReadback())
                return R5_UNEXPECTED;
            const D3D12_RESOURCE_BARRIER enter = transition(mask_.Get(),
                D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_COPY_SOURCE);
            list->ResourceBarrier(1, &enter);
            D3D12_TEXTURE_COPY_LOCATION destination{};
            destination.pResource = readback_.Get();
            destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            destination.PlacedFootprint.Footprint = maskFootprint_;
            D3D12_TEXTURE_COPY_LOCATION source{};
            source.pResource = mask_.Get();
            source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
            const D3D12_RESOURCE_BARRIER leave = transition(mask_.Get(),
                D3D12_RESOURCE_STATE_COPY_SOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET);
            list->ResourceBarrier(1, &leave);
            captured_ = true;
            return S_OK;
        }

        // Post-fence read of the last completed capture as tight RGBA8 rows.
        HRESULT readMask(std::vector<std::uint8_t>& out) const noexcept
        {
            if (device_ == nullptr || width_ == 0 || height_ == 0)
                return E_INVALIDARG;
            if (!sampled_ || !captured_ || !readback_ ||
                readbackBytes_ == 0)
            {
                return R5_UNEXPECTED;
            }
            try
            {
                const UINT64 tightRow = static_cast<UINT64>(width_) * 4ull;
                const UINT64 tightBytes =
                    tightRow * static_cast<UINT64>(height_);
                if (tightBytes == 0 || tightBytes > kMaxReadbackBytes ||
                    tightBytes > std::numeric_limits<std::size_t>::max() ||
                    !validOwned() || !validReadback())
                {
                    return R5_UNEXPECTED;
                }
                std::vector<std::uint8_t> bytes;
                bytes.resize(static_cast<std::size_t>(tightBytes));
                const D3D12_RANGE readRange{
                    0, static_cast<SIZE_T>(readbackBytes_),
                };
                void* cpu = nullptr;
                const HRESULT hr =
                    readback_->Map(0, &readRange, &cpu);
                if (FAILED(hr) || cpu == nullptr)
                    return FAILED(hr) ? hr : E_FAIL;
                const BYTE* source = static_cast<const BYTE*>(cpu);
                const std::size_t rowBytes =
                    static_cast<std::size_t>(tightRow);
                for (UINT y = 0; y < height_; ++y)
                {
                    std::memcpy(bytes.data() +
                        static_cast<std::size_t>(y) * rowBytes,
                        source + static_cast<std::size_t>(y) *
                            static_cast<std::size_t>(
                                maskFootprint_.RowPitch),
                        rowBytes);
                }
                const D3D12_RANGE wrote{ 0, 0 };
                readback_->Unmap(0, &wrote);
                out.swap(bytes);
                return S_OK;
            }
            catch (...)
            {
                return E_FAIL;
            }
        }

        // Owned resources: mask, scratch and (when sampled) readback.
        UINT64 count() const noexcept
        {
            UINT64 count = 0;
            if (mask_)
                ++count;
            if (scratch_)
                ++count;
            if (readback_)
                ++count;
            return count;
        }

    private:
        friend class DistortionPass;

        static bool validSceneTexture(ID3D12Resource* texture, UINT width,
            UINT height) noexcept
        {
            if (texture == nullptr)
                return false;
            const D3D12_RESOURCE_DESC desc = texture->GetDesc();
            return desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D &&
                desc.Width == width && desc.Height == height &&
                desc.DepthOrArraySize == 1 && desc.MipLevels == 1 &&
                desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT &&
                desc.SampleDesc.Count == 1 &&
                desc.SampleDesc.Quality == 0 &&
                desc.Layout == D3D12_TEXTURE_LAYOUT_UNKNOWN &&
                (desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) &&
                !(desc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE);
        }

        static bool validPositionTexture(ID3D12Resource* texture, UINT width,
            UINT height) noexcept
        {
            if (texture == nullptr)
                return false;
            const D3D12_RESOURCE_DESC desc = texture->GetDesc();
            return desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D &&
                desc.Width == width && desc.Height == height &&
                desc.DepthOrArraySize == 1 && desc.MipLevels == 1 &&
                desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT &&
                desc.SampleDesc.Count == 1 &&
                desc.SampleDesc.Quality == 0 &&
                desc.Layout == D3D12_TEXTURE_LAYOUT_UNKNOWN &&
                !(desc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE);
        }

        static bool validOwnedTexture(ID3D12Resource* texture, UINT width,
            UINT height, DXGI_FORMAT format) noexcept
        {
            if (texture == nullptr)
                return false;
            const D3D12_RESOURCE_DESC desc = texture->GetDesc();
            return desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D &&
                desc.Width == width && desc.Height == height &&
                desc.DepthOrArraySize == 1 && desc.MipLevels == 1 &&
                desc.Format == format &&
                desc.SampleDesc.Count == 1 &&
                desc.SampleDesc.Quality == 0 &&
                desc.Layout == D3D12_TEXTURE_LAYOUT_UNKNOWN &&
                (desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) &&
                !(desc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE);
        }

        bool validOwned() const noexcept
        {
            return sized_ && width_ != 0 && height_ != 0 &&
                validOwnedTexture(mask_.Get(), width_, height_,
                    DXGI_FORMAT_R8G8B8A8_UNORM) &&
                validOwnedTexture(scratch_.Get(), width_, height_,
                    DXGI_FORMAT_R16G16B16A16_FLOAT) &&
                rtvHeap_ && srvHeap_ && rtvStride_ != 0 &&
                srvStride_ != 0 &&
                maskRtv().ptr != 0 && scratchRtv().ptr != 0 &&
                srv(kMaskSrv).ptr != 0 && srv(kPositionSrv).ptr != 0 &&
                srv(kSceneSrv).ptr != 0 && srv(kScratchSrv).ptr != 0;
        }

        bool validReadback() const noexcept
        {
            if (!readback_ || readbackBytes_ == 0)
                return false;
            const UINT64 tightRow = static_cast<UINT64>(width_) * 4ull;
            return maskFootprint_.Format == DXGI_FORMAT_R8G8B8A8_UNORM &&
                maskFootprint_.Width == width_ &&
                maskFootprint_.Height == height_ &&
                maskFootprint_.Depth == 1 &&
                maskFootprint_.RowPitch >= tightRow &&
                readbackBytes_ <= kMaxReadbackBytes &&
                readbackBytes_ <=
                    std::numeric_limits<SIZE_T>::max();
        }

        D3D12_CPU_DESCRIPTOR_HANDLE rtv(UINT index) const noexcept
        {
            if (index >= kRtvCount || !rtvHeap_ || rtvStride_ == 0)
                return D3D12_CPU_DESCRIPTOR_HANDLE{};
            D3D12_CPU_DESCRIPTOR_HANDLE handle =
                rtvHeap_->GetCPUDescriptorHandleForHeapStart();
            handle.ptr += static_cast<SIZE_T>(index) * rtvStride_;
            return handle;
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

        HRESULT createResources(ID3D12Device* device, UINT width, UINT height,
            ID3D12Resource* scene, ID3D12Resource* position)
        {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_RESOURCE_DESC maskDesc{};
            maskDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            maskDesc.Width = width;
            maskDesc.Height = height;
            maskDesc.DepthOrArraySize = 1;
            maskDesc.MipLevels = 1;
            maskDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            maskDesc.SampleDesc.Count = 1;
            maskDesc.SampleDesc.Quality = 0;
            maskDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
            maskDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            D3D12_CLEAR_VALUE maskClear{};
            maskClear.Format = maskDesc.Format;
            std::memcpy(maskClear.Color, kDistortionMaskClear, sizeof(maskClear.Color));
            HRESULT hr = device->CreateCommittedResource(&heap,
                D3D12_HEAP_FLAG_NONE, &maskDesc,
                D3D12_RESOURCE_STATE_RENDER_TARGET, &maskClear,
                IID_PPV_ARGS(&mask_));
            if (FAILED(hr) || !mask_)
                return FAILED(hr) ? hr : E_FAIL;

            D3D12_RESOURCE_DESC scratchDesc = maskDesc;
            scratchDesc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            hr = device->CreateCommittedResource(&heap,
                D3D12_HEAP_FLAG_NONE, &scratchDesc,
                D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr,
                IID_PPV_ARGS(&scratch_));
            if (FAILED(hr) || !scratch_)
                return FAILED(hr) ? hr : E_FAIL;

            D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{};
            rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
            rtvDesc.NumDescriptors = kRtvCount;
            hr = device->CreateDescriptorHeap(&rtvDesc,
                IID_PPV_ARGS(&rtvHeap_));
            if (FAILED(hr) || !rtvHeap_)
                return FAILED(hr) ? hr : E_FAIL;
            D3D12_DESCRIPTOR_HEAP_DESC srvDesc{};
            srvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
            srvDesc.NumDescriptors = kSrvCount;
            srvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
            hr = device->CreateDescriptorHeap(&srvDesc,
                IID_PPV_ARGS(&srvHeap_));
            if (FAILED(hr) || !srvHeap_)
                return FAILED(hr) ? hr : E_FAIL;
            rtvStride_ = device->GetDescriptorHandleIncrementSize(
                D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
            srvStride_ = device->GetDescriptorHandleIncrementSize(
                D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            if (rtvStride_ == 0 || srvStride_ == 0)
                return R5_UNEXPECTED;

            D3D12_CPU_DESCRIPTOR_HANDLE rtvBase =
                rtvHeap_->GetCPUDescriptorHandleForHeapStart();
            {
                D3D12_RENDER_TARGET_VIEW_DESC view{};
                view.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
                D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvBase;
                handle.ptr += static_cast<SIZE_T>(kMaskRtv) * rtvStride_;
                device->CreateRenderTargetView(mask_.Get(), &view, handle);
            }
            {
                D3D12_RENDER_TARGET_VIEW_DESC view{};
                view.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
                view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
                D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvBase;
                handle.ptr += static_cast<SIZE_T>(kScratchRtv) * rtvStride_;
                device->CreateRenderTargetView(scratch_.Get(), &view, handle);
            }

            D3D12_CPU_DESCRIPTOR_HANDLE srvBase =
                srvHeap_->GetCPUDescriptorHandleForHeapStart();
            createSrv(device, mask_.Get(), DXGI_FORMAT_R8G8B8A8_UNORM,
                srvBase, kMaskSrv, srvStride_);
            createSrv(device, position, DXGI_FORMAT_R16G16B16A16_FLOAT,
                srvBase, kPositionSrv, srvStride_);
            createSrv(device, scene, DXGI_FORMAT_R16G16B16A16_FLOAT,
                srvBase, kSceneSrv, srvStride_);
            createSrv(device, scratch_.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT,
                srvBase, kScratchSrv, srvStride_);

            D3D12_PLACED_SUBRESOURCE_FOOTPRINT placed{};
            UINT rows = 0;
            UINT64 rowBytes = 0;
            UINT64 totalBytes = 0;
            device->GetCopyableFootprints(&maskDesc, 0, 1, 0, &placed,
                &rows, &rowBytes, &totalBytes);
            const UINT64 tightRow = static_cast<UINT64>(width) * 4ull;
            if (rows != height || rowBytes != tightRow ||
                placed.Footprint.Format != DXGI_FORMAT_R8G8B8A8_UNORM ||
                placed.Footprint.Width != width ||
                placed.Footprint.Height != height ||
                placed.Footprint.Depth != 1 ||
                placed.Footprint.RowPitch < tightRow ||
                totalBytes == 0 || totalBytes > kMaxReadbackBytes ||
                totalBytes > std::numeric_limits<SIZE_T>::max())
            {
                return R5_UNEXPECTED;
            }
            maskFootprint_ = placed.Footprint;
            readbackBytes_ = totalBytes;
            return S_OK;
        }

        static void createSrv(ID3D12Device* device, ID3D12Resource* texture,
            DXGI_FORMAT format,
            D3D12_CPU_DESCRIPTOR_HANDLE base, UINT slot, UINT stride) noexcept
        {
            D3D12_SHADER_RESOURCE_VIEW_DESC view{};
            view.Format = format;
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            view.Shader4ComponentMapping =
                D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            view.Texture2D.MostDetailedMip = 0;
            view.Texture2D.MipLevels = 1;
            D3D12_CPU_DESCRIPTOR_HANDLE handle = base;
            handle.ptr += static_cast<SIZE_T>(slot) * stride;
            device->CreateShaderResourceView(texture, &view, handle);
        }

        HRESULT ensureReadback(ID3D12Device* device)
        {
            if (readback_)
                return S_OK;
            if (readbackBytes_ == 0 ||
                readbackBytes_ > kMaxReadbackBytes ||
                readbackBytes_ > std::numeric_limits<SIZE_T>::max())
            {
                return R5_UNEXPECTED;
            }
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_READBACK;
            D3D12_RESOURCE_DESC buffer{};
            buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            buffer.Width = readbackBytes_;
            buffer.Height = 1;
            buffer.DepthOrArraySize = 1;
            buffer.MipLevels = 1;
            buffer.Format = DXGI_FORMAT_UNKNOWN;
            buffer.SampleDesc.Count = 1;
            buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            Microsoft::WRL::ComPtr<ID3D12Resource> fresh;
            const HRESULT hr = device->CreateCommittedResource(&heap,
                D3D12_HEAP_FLAG_NONE, &buffer,
                D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                IID_PPV_ARGS(&fresh));
            if (FAILED(hr) || !fresh)
                return FAILED(hr) ? hr : E_FAIL;
            readback_ = std::move(fresh);
            return S_OK;
        }

        void releaseResources() noexcept
        {
            mask_.Reset();
            scratch_.Reset();
            readback_.Reset();
            rtvHeap_.Reset();
            srvHeap_.Reset();
            rtvStride_ = 0;
            srvStride_ = 0;
            maskFootprint_ = D3D12_SUBRESOURCE_FOOTPRINT{};
            readbackBytes_ = 0;
            width_ = 0;
            height_ = 0;
            scene_ = nullptr;
            position_ = nullptr;
            sized_ = false;
        }

        Microsoft::WRL::ComPtr<ID3D12Resource> mask_;
        Microsoft::WRL::ComPtr<ID3D12Resource> scratch_;
        Microsoft::WRL::ComPtr<ID3D12Resource> readback_;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap_;
        UINT rtvStride_ = 0;
        UINT srvStride_ = 0;
        D3D12_SUBRESOURCE_FOOTPRINT maskFootprint_{};
        UINT64 readbackBytes_ = 0;
        UINT width_ = 0;
        UINT height_ = 0;
        ID3D12Device* device_ = nullptr;
        ID3D12Resource* scene_ = nullptr;
        ID3D12Resource* position_ = nullptr;
        bool sized_ = false;
        bool sampled_ = false;
        bool captured_ = false;
    };

    DistortionPass() = default;
    DistortionPass(const DistortionPass&) = delete;
    DistortionPass& operator=(const DistortionPass&) = delete;
    ~DistortionPass() = default;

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
            hr = compileStage("PSCombine", "ps_5_0", ps);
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
            hr = createPso(device, vs.Get(), ps.Get());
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

    // Clears the dedicated full-size mask to R4's (127,127,0,127)/255.
    HRESULT clearMask(ID3D12GraphicsCommandList* list, Target& target) noexcept
    {
        if (list == nullptr)
            return E_INVALIDARG;
        if (!ready_ || device_ == nullptr || root_ == nullptr ||
            combinePso_ == nullptr)
        {
            return R5_UNEXPECTED;
        }
        if (target.device_ != device_ || !target.validOwned() ||
            target.maskRtv().ptr == 0)
        {
            return R5_UNEXPECTED;
        }
        list->ClearRenderTargetView(target.maskRtv(), kDistortionMaskClear, 0, nullptr);
        return S_OK;
    }

    // Exact R4 distortion combine: mask + Position -> Scene through the full
    // RGBA16F scratch, copied back into Scene. Scene enters/exits RT.
    HRESULT combine(ID3D12GraphicsCommandList* list, Target& target,
        ID3D12Resource* scene, ID3D12Resource* position) noexcept
    {
        if (list == nullptr || scene == nullptr || position == nullptr)
            return E_INVALIDARG;
        if (!ready_ || device_ == nullptr || !root_ || !combinePso_)
            return R5_UNEXPECTED;
        if (target.device_ != device_ || !target.validOwned())
            return R5_UNEXPECTED;
        if (target.width_ == 0 || target.height_ == 0 ||
            target.width_ > kMaxDimension ||
            target.height_ > kMaxDimension ||
            static_cast<UINT64>(target.width_) *
                static_cast<UINT64>(target.height_) > kMaxPixels)
        {
            return R5_UNEXPECTED;
        }
        if (target.scene_ != scene || target.position_ != position)
            return R5_UNEXPECTED;
        if (!Target::validSceneTexture(scene, target.width_, target.height_) ||
            !Target::validPositionTexture(position, target.width_,
                target.height_))
        {
            return R5_UNEXPECTED;
        }
        const D3D12_CPU_DESCRIPTOR_HANDLE scratchRtv = target.scratchRtv();
        if (target.scratchTexture() == nullptr ||
            scratchRtv.ptr == 0 || target.srvHeap() == nullptr)
        {
            return R5_UNEXPECTED;
        }
        try
        {
            D3D12_RESOURCE_BARRIER enter[2]{};
            enter[0] = Target::transition(scene,
                D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            enter[1] = Target::transition(target.maskTexture(),
                D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            list->ResourceBarrier(2, enter);

            ID3D12DescriptorHeap* heaps[1] = { target.srvHeap() };
            list->SetDescriptorHeaps(1, heaps);
            list->SetGraphicsRootSignature(root_.Get());
            list->SetPipelineState(combinePso_.Get());
            const UINT words[4] = {
                target.width_, target.height_, 0u, 0u,
            };
            list->SetGraphicsRoot32BitConstants(0, 4, words, 0);
            list->SetGraphicsRootDescriptorTable(1, target.srv(0));
            D3D12_VIEWPORT viewport{};
            viewport.Width = static_cast<float>(target.width_);
            viewport.Height = static_cast<float>(target.height_);
            viewport.MaxDepth = 1.0f;
            list->RSSetViewports(1, &viewport);
            const D3D12_RECT scissor{
                0, 0, static_cast<LONG>(target.width_),
                static_cast<LONG>(target.height_),
            };
            list->RSSetScissorRects(1, &scissor);
            list->IASetPrimitiveTopology(
                D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            list->OMSetRenderTargets(1, &scratchRtv, FALSE, nullptr);
            list->DrawInstanced(3, 1, 0, 0);

            D3D12_RESOURCE_BARRIER after[3]{};
            after[0] = Target::transition(target.scratchTexture(),
                D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_COPY_SOURCE);
            after[1] = Target::transition(scene,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                D3D12_RESOURCE_STATE_COPY_DEST);
            after[2] = Target::transition(target.maskTexture(),
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET);
            list->ResourceBarrier(3, after);
            list->CopyResource(scene, target.scratchTexture());
            D3D12_RESOURCE_BARRIER leave[2]{};
            leave[0] = Target::transition(scene,
                D3D12_RESOURCE_STATE_COPY_DEST,
                D3D12_RESOURCE_STATE_RENDER_TARGET);
            leave[1] = Target::transition(target.scratchTexture(),
                D3D12_RESOURCE_STATE_COPY_SOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET);
            list->ResourceBarrier(2, leave);
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    UINT64 count() const noexcept
    {
        return (root_ ? 1u : 0u) + (combinePso_ ? 1u : 0u);
    }

    void reset() noexcept
    {
        combinePso_.Reset();
        root_.Reset();
        vs_.Reset();
        ps_.Reset();
        device_ = nullptr;
        ready_ = false;
    }

private:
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
        const HRESULT hr = r5_shader::compile(distortion_shader::source,
            sizeof(distortion_shader::source) - 1,
            "r5_native_distortion.h", nullptr, nullptr, entry, profile,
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

    static bool singleTarget0(ID3D12ShaderReflection* reflection) noexcept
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
        if (FAILED(hr) || shader.ConstantBuffers != 0 ||
            shader.BoundResources != 0 ||
            !hasSemantic(reflection.Get(), true, "SV_VertexID", 0) ||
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
        if (FAILED(hr) || shader.ConstantBuffers != 1 ||
            shader.BoundResources != 5 ||
            !hasSemantic(reflection.Get(), true, "SV_Position", 0) ||
            !singleTarget0(reflection.Get()))
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        bool cbuffer = false;
        bool t0 = false;
        bool t1 = false;
        bool t2 = false;
        bool sampler = false;
        for (UINT i = 0; i < shader.BoundResources; ++i)
        {
            D3D12_SHADER_INPUT_BIND_DESC bind{};
            hr = reflection->GetResourceBindingDesc(i, &bind);
            if (FAILED(hr) || bind.BindCount != 1 || bind.Space != 0)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            if (bind.Type == D3D_SIT_CBUFFER && bind.BindPoint == 0 &&
                bind.Name != nullptr &&
                std::strcmp(bind.Name, "DistortionConstants") == 0)
            {
                cbuffer = true;
            }
            else if (bind.Type == D3D_SIT_TEXTURE && bind.BindPoint == 0 &&
                bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D)
                t0 = true;
            else if (bind.Type == D3D_SIT_TEXTURE && bind.BindPoint == 1 &&
                bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D)
                t1 = true;
            else if (bind.Type == D3D_SIT_TEXTURE && bind.BindPoint == 2 &&
                bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D)
                t2 = true;
            else if (bind.Type == D3D_SIT_SAMPLER && bind.BindPoint == 0 &&
                bind.Dimension == D3D_SRV_DIMENSION_UNKNOWN)
                sampler = true;
            else
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        if (!cbuffer || !t0 || !t1 || !t2 || !sampler)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        ID3D12ShaderReflectionConstantBuffer* buffer =
            reflection->GetConstantBufferByName("DistortionConstants");
        if (buffer == nullptr)
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        D3D12_SHADER_BUFFER_DESC bufferDesc{};
        if (FAILED(buffer->GetDesc(&bufferDesc)) ||
            bufferDesc.Size != 16 || bufferDesc.Variables != 2)
        {
            return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
        }
        const char* names[2] = { "dimensions", "padding" };
        const UINT offsets[2] = { 0, 8 };
        const UINT sizes[2] = { 8, 8 };
        for (UINT i = 0; i < 2; ++i)
        {
            ID3D12ShaderReflectionVariable* variable =
                buffer->GetVariableByName(names[i]);
            if (variable == nullptr)
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            D3D12_SHADER_VARIABLE_DESC variableDesc{};
            hr = variable->GetDesc(&variableDesc);
            if (FAILED(hr))
                return hr;
            if (variableDesc.StartOffset != offsets[i] ||
                variableDesc.Size != sizes[i])
            {
                return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
            }
        }
        return S_OK;
    }

    HRESULT createRoot(ID3D12Device* device)
    {
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants.ShaderRegister = 0;
        params[0].Constants.RegisterSpace = 0;
        params[0].Constants.Num32BitValues = 4;
        params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_DESCRIPTOR_RANGE range{};
        range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        range.NumDescriptors = 3;
        range.BaseShaderRegister = 0;
        range.RegisterSpace = 0;
        range.OffsetInDescriptorsFromTableStart = 0;
        params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable.NumDescriptorRanges = 1;
        params[1].DescriptorTable.pDescriptorRanges = &range;
        params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
        sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MipLODBias = 0.0f;
        sampler.MaxAnisotropy = 1;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        sampler.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
        sampler.MinLOD = 0.0f;
        sampler.MaxLOD = 0.0f;
        sampler.ShaderRegister = 0;
        sampler.RegisterSpace = 0;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters = 2;
        desc.pParameters = params;
        desc.NumStaticSamplers = 1;
        desc.pStaticSamplers = &sampler;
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

    HRESULT createPso(ID3D12Device* device, ID3DBlob* vs, ID3DBlob* ps)
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
        desc.pRootSignature = root_.Get();
        desc.VS.pShaderBytecode = vs->GetBufferPointer();
        desc.VS.BytecodeLength = vs->GetBufferSize();
        desc.PS.pShaderBytecode = ps->GetBufferPointer();
        desc.PS.BytecodeLength = ps->GetBufferSize();
        desc.BlendState.IndependentBlendEnable = FALSE;
        desc.BlendState.RenderTarget[0].BlendEnable = FALSE;
        desc.BlendState.RenderTarget[0].LogicOpEnable = FALSE;
        desc.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_ONE;
        desc.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_ZERO;
        desc.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
        desc.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
        desc.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ZERO;
        desc.BlendState.RenderTarget[0].BlendOpAlpha =
            D3D12_BLEND_OP_ADD;
        desc.BlendState.RenderTarget[0].LogicOp = D3D12_LOGIC_OP_NOOP;
        desc.BlendState.RenderTarget[0].RenderTargetWriteMask =
            D3D12_COLOR_WRITE_ENABLE_ALL;
        desc.SampleMask = UINT_MAX;
        desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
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
        desc.DepthStencilState.DepthEnable = FALSE;
        desc.DepthStencilState.DepthWriteMask =
            D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthStencilState.DepthFunc =
            D3D12_COMPARISON_FUNC_ALWAYS;
        desc.DepthStencilState.StencilEnable = FALSE;
        desc.IBStripCutValue =
            D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
        desc.PrimitiveTopologyType =
            D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        desc.NumRenderTargets = 1;
        desc.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.DSVFormat = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        const HRESULT hr = r5_shader::graphicsPipeline(device,
            &desc, IID_PPV_ARGS(&combinePso_));
        return FAILED(hr) || !combinePso_
            ? (FAILED(hr) ? hr : E_FAIL) : S_OK;
    }

    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> combinePso_;
    Microsoft::WRL::ComPtr<ID3DBlob> vs_;
    Microsoft::WRL::ComPtr<ID3DBlob> ps_;
    ID3D12Device* device_ = nullptr;
    bool ready_ = false;
};

} // namespace r5::native
