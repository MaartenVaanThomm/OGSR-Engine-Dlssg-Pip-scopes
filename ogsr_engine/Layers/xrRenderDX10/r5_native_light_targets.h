#pragma once

// r5_native_light_targets.h — N7 M1 A deferred-lighting attachments.
//
// Author — Muse Spark 1.3 (T3 Code harness).
// N7 M4 second projected cookie (cookie2) by Muse Spark 1.3 (T3 Code harness).
//
// Standalone header-only unit. No PCH, no engine includes — only the
// Windows SDK, WRL and the C++ standard library, plus the portable
// level_local.h stock (standard C++ only, for the 80-slice count).
// C++20, NOMINMAX,
// namespace r5::native. CPU-recorded D3D12 work only; no waits, no
// persistent maps, no exceptions escape, no global state.
//
// One LightTargets is embedded later in each r5_native_live.h
// LevelLive::Target (one per view per independently retired slot). It
// owns four render-target textures plus their readbacks and descriptor
// heaps; the G-buffer ID texture stays caller-owned and non-owning here.
//
// Caller lifetime and fence preconditions (all must hold):
// - ensure() runs only at retired slot reuse, when no fence still
//   references the previous contents. The caller passes the live R5
//   ID resource (R32_UINT, same width/height); it stays non-owned and
//   must outlive submission of the frame that samples it.
// - The caller owns every state transition and binding, including the
//   initial clears. At capture() all four owned planes must already be
//   back in D3D12_RESOURCE_STATE_RENDER_TARGET.
// - read() runs only after the caller fences the submission that
//   recorded capture(); the copy into each readback completes there.
// - reset() and any resizing ensure() run only while the queue is idle
//   for this instance (no in-flight capture). Readbacks are otherwise
//   retained across frames so no allocation happens per frame.
// - Recording or cancellation alone never recycles anything: only
//   ensure() on resize, or reset(), releases resources.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "../../Include/level_local.h"

#include "r5_native_fail.h"

namespace r5::native
{

class LightTargets
{
public:
    enum class Plane : unsigned
    {
        Albedo = 0,
        Position = 1,
        Accum = 2,
        Scene = 3,
    };

    static constexpr UINT kMaxDimension = 16384;
    static constexpr UINT64 kMaxPixels = 33554432;
    // Worst-case padded footprint for legal extents: 8 bytes/pixel over
    // kMaxPixels is 256 MiB tight, plus up to 255 pad bytes per row over
    // at most kMaxDimension rows (256 * 16384 = 4 MiB). The cap covers
    // every legal extent so a legal ensure() never fails on size alone.
    static constexpr UINT64 kMaxReadbackBytes =
        256ull * 1024ull * 1024ull + 256ull * 16384ull;
    static constexpr UINT kPlaneCount = 4;
    // slot 0: ID, 1..4: planes in Plane order, 5..6: environment cubes,
    // 7..9: receiver shadow maps, 10: camera depth, 11: local depth
    // array, 12: local cookie, 13: second local cookie (Texture2D SRVs
    // except slot 11 which is a Texture2DArray; local slots are
    // non-owned, rewritten fresh by DeferredPass::record; null when
    // local shadowing is off or the second cookie is unused).
    static constexpr UINT kSrvCount = 15;
    // 14: owned copy of the sky-only Scene, taken before the resolve (M3).
    static constexpr UINT kSkySrv = 14;
    static constexpr UINT kEnvSrvStart = 5;
    static constexpr UINT kShadowSrvStart = 7;
    static constexpr UINT kCameraDepthSrv = 10;
    static constexpr UINT kLocalDepthSrv = 11;
    static constexpr UINT kLocalCookieSrv = 12;
    static constexpr UINT kLocalCookie2Srv = 13;

    LightTargets() = default;
    LightTargets(const LightTargets&) = delete;
    LightTargets& operator=(const LightTargets&) = delete;
    // Moves transfer every owned resource and all bound state, then leave
    // the source invalid: it rejects capture()/read() until its own next
    // successful ensure(). The defaulted move would copy the flags while
    // the ComPtrs empty out, leaving a source that still claims sized_/
    // sampled_ against resources it no longer owns.
    LightTargets(LightTargets&& other) noexcept
    {
        *this = std::move(other);
    }
    LightTargets& operator=(LightTargets&& other) noexcept
    {
        if (this != &other)
        {
            for (unsigned i = 0; i < kPlaneCount; ++i)
            {
                textures_[i] = std::move(other.textures_[i]);
                readbacks_[i] = std::move(other.readbacks_[i]);
                footprints_[i] = other.footprints_[i];
                readbackBytes_[i] = other.readbackBytes_[i];
            }
            skyCopy_ = std::move(other.skyCopy_);
            rtvHeap_ = std::move(other.rtvHeap_);
            srvHeap_ = std::move(other.srvHeap_);
            rtvStride_ = other.rtvStride_;
            srvStride_ = other.srvStride_;
            id_ = other.id_;
            width_ = other.width_;
            height_ = other.height_;
            sampled_ = other.sampled_;
            sized_ = other.sized_;
            captured_ = other.captured_;
            other.invalidate();
        }
        return *this;
    }
    ~LightTargets() = default;

    // Validates the caller-owned ID texture (R32_UINT, single slice/mip/
    // sample, shader-resource compatible: DENY_SHADER_RESOURCE is
    // rejected) and (re)creates the owned planes, RTV heap and SRV heap
    // when the extent changed. Keeps existing planes and readbacks on
    // same-size reuse; rebinds the ID SRV slot unconditionally and creates
    // the readbacks lazily only when sampled is true. Never releases on
    // unsampled reuse: readbacks persist until resize or reset() at idle.
    // Every call invalidates the previous capture: read() stays rejected
    // until the next sampled capture(). Any failure leaves the object
    // invalid for capture() and read().
    HRESULT ensure(ID3D12Device* device, UINT width, UINT height,
        ID3D12Resource* id, bool sampled)
    {
        // Any new retired binding invalidates the previous capture: read()
        // stays rejected until the next sampled capture() records afresh.
        // sampled_ is cleared here too, before any validation, so an
        // early-return failure below (bad extent, bad ID, DENY) leaves
        // capture()/read() rejected instead of aliasing stale planes from
        // a previous successful sampled ensure(). Owned resources are
        // retained: only a resize or reset() releases them.
        captured_ = false;
        sampled_ = false;
        if (device == nullptr || id == nullptr)
            return E_INVALIDARG;
        if (width == 0 || height == 0 || width > kMaxDimension ||
            height > kMaxDimension)
        {
            return E_INVALIDARG;
        }
        if (static_cast<UINT64>(width) * static_cast<UINT64>(height) > kMaxPixels)
            return E_INVALIDARG;

        const D3D12_RESOURCE_DESC idDesc = id->GetDesc();
        if (idDesc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
            idDesc.Width != width || idDesc.Height != height ||
            idDesc.DepthOrArraySize != 1 || idDesc.MipLevels != 1 ||
            idDesc.Format != DXGI_FORMAT_R32_UINT ||
            idDesc.SampleDesc.Count != 1 || idDesc.SampleDesc.Quality != 0)
        {
            return E_INVALIDARG;
        }
        if (idDesc.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE)
        {
            return E_INVALIDARG;
        }

        if (sized_ && width_ == width && height_ == height && textures_[0])
        {
            // Rebind unconditionally: a recycled COM address may compare
            // equal while naming a different resource, and slot 0 must
            // alias the exact ID texture passed to this ensure().
            id_ = id;
            refreshIdSrv(device);
            sampled_ = sampled;
            if (sampled)
            {
                const HRESULT hr = ensureReadbacks(device);
                if (FAILED(hr))
                {
                    invalidate();
                    return hr;
                }
            }
            return S_OK;
        }

        // Resize (or first use): release everything owned, then rebuild.
        // Runs only at retired reuse, so no fence is outstanding here.
        // Any failure below leaves the object invalid for capture()/read().
        invalidate();
        HRESULT hr = createPlanes(device, width, height);
        if (FAILED(hr))
            return hr;
        hr = createHeaps(device);
        if (FAILED(hr))
        {
            invalidate();
            return hr;
        }
        width_ = width;
        height_ = height;
        id_ = id;
        createViews(device);
        hr = computeFootprints(device, width, height);
        if (FAILED(hr))
        {
            invalidate();
            return hr;
        }
        sized_ = true;
        sampled_ = sampled;
        if (sampled)
        {
            hr = ensureReadbacks(device);
            if (FAILED(hr))
            {
                invalidate();
                return hr;
            }
        }
        return S_OK;
    }

    // Rests in PIXEL_SHADER_RESOURCE between recordings.
    ID3D12Resource* skyCopy() const { return skyCopy_.Get(); }

    ID3D12Resource* texture(Plane plane) const
    {
        const unsigned index = static_cast<unsigned>(plane);
        if (index >= kPlaneCount)
            return nullptr;
        return textures_[index].Get();
    }

    D3D12_CPU_DESCRIPTOR_HANDLE rtv(Plane plane) const
    {
        const unsigned index = static_cast<unsigned>(plane);
        if (index >= kPlaneCount || !rtvHeap_ || rtvStride_ == 0)
            return D3D12_CPU_DESCRIPTOR_HANDLE{};
        D3D12_CPU_DESCRIPTOR_HANDLE handle =
            rtvHeap_->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(rtvStride_ * index);
        return handle;
    }

    ID3D12DescriptorHeap* srvHeap() const { return srvHeap_.Get(); }

    D3D12_GPU_DESCRIPTOR_HANDLE srv(UINT index) const
    {
        if (index >= kSrvCount || !srvHeap_ || srvStride_ == 0)
            return D3D12_GPU_DESCRIPTOR_HANDLE{};
        D3D12_GPU_DESCRIPTOR_HANDLE handle =
            srvHeap_->GetGPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<ULONGLONG>(srvStride_ * index);
        return handle;
    }

    // CPU-side twin of srv(): DeferredPass::record rewrites the
    // environment and receiver-shadow slots through these handles on every
    // record. The heap stays shader-visible; only the CPU handle is used
    // for the write, so no extra binding state is needed here.
    D3D12_CPU_DESCRIPTOR_HANDLE srvCpu(UINT index) const
    {
        if (index >= kSrvCount || !srvHeap_ || srvStride_ == 0)
            return D3D12_CPU_DESCRIPTOR_HANDLE{};
        D3D12_CPU_DESCRIPTOR_HANDLE handle =
            srvHeap_->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(srvStride_ * index);
        return handle;
    }

    // Copies each owned plane into its readback: RT -> COPY_SOURCE -> RT.
    // Requires a sampled ensure(), all planes in RENDER_TARGET, and
    // present readbacks. Records barriers and whole-resource copies only;
    // the caller owns every other transition and the submit fence. Any
    // failure invalidates the previous capture: read() stays rejected
    // until the next successful capture().
    HRESULT capture(ID3D12GraphicsCommandList* list)
    {
        if (list == nullptr)
        {
            captured_ = false;
            return E_INVALIDARG;
        }
        if (!sized_ || !sampled_)
        {
            captured_ = false;
            return R5_UNEXPECTED;
        }
        for (unsigned i = 0; i < kPlaneCount; ++i)
        {
            if (!textures_[i] || !readbacks_[i])
            {
                captured_ = false;
                return R5_UNEXPECTED;
            }
        }

        D3D12_RESOURCE_BARRIER enter[kPlaneCount]{};
        for (unsigned i = 0; i < kPlaneCount; ++i)
            enter[i] = transition(textures_[i].Get(),
                D3D12_RESOURCE_STATE_RENDER_TARGET,
                D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->ResourceBarrier(kPlaneCount, enter);

        for (unsigned i = 0; i < kPlaneCount; ++i)
            copyToReadback(list, readbacks_[i].Get(), footprints_[i],
                textures_[i].Get());

        D3D12_RESOURCE_BARRIER leave[kPlaneCount]{};
        for (unsigned i = 0; i < kPlaneCount; ++i)
            leave[i] = transition(textures_[i].Get(),
                D3D12_RESOURCE_STATE_COPY_SOURCE,
                D3D12_RESOURCE_STATE_RENDER_TARGET);
        list->ResourceBarrier(kPlaneCount, leave);
        captured_ = true;
        return S_OK;
    }

    // Copies one plane out of its readback into tight rows. Requires a
    // sampled ensure(), a capture() recorded after that ensure(), and the
    // caller's fence completion for that submission. Reads issued after a
    // newer ensure() but before its capture() are rejected. Maps with an
    // accurate read range,
    // skips footprint padding, never holds the map, and unmaps with an
    // empty write range. Invalid planes return E_INVALIDARG and leave
    // out untouched.
    HRESULT read(Plane plane, std::vector<std::uint8_t>& out) const
    {
        const unsigned index = static_cast<unsigned>(plane);
        if (index >= kPlaneCount)
            return E_INVALIDARG;
        if (!sized_ || !sampled_ || !captured_ || !readbacks_[index])
            return R5_UNEXPECTED;
        if (width_ == 0 || height_ == 0)
            return R5_UNEXPECTED;

        const UINT64 tightRow =
            static_cast<UINT64>(width_) * static_cast<UINT64>(pixelBytes(index));
        const D3D12_SUBRESOURCE_FOOTPRINT& footprint = footprints_[index];
        if (footprint.RowPitch < tightRow || footprint.Height != height_ ||
            footprint.Width != width_)
        {
            return R5_UNEXPECTED;
        }
        const UINT64 totalBytes = readbackBytes_[index];
        if (totalBytes == 0 || totalBytes > kMaxReadbackBytes)
            return R5_UNEXPECTED;

        const UINT64 tightBytes = tightRow * static_cast<UINT64>(height_);
        if (tightBytes == 0 || tightBytes > kMaxReadbackBytes)
            return R5_UNEXPECTED;
        const std::size_t outBytes = static_cast<std::size_t>(tightBytes);
        try
        {
            out.resize(outBytes);
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }

        const D3D12_RANGE readRange{ 0, static_cast<SIZE_T>(totalBytes) };
        void* cpu = nullptr;
        ID3D12Resource* readback = readbacks_[index].Get();
        const HRESULT hr = readback->Map(0, &readRange, &cpu);
        if (FAILED(hr) || cpu == nullptr)
            return FAILED(hr) ? hr : E_FAIL;

        const BYTE* src = static_cast<const BYTE*>(cpu);
        BYTE* dst = out.data();
        const std::size_t rowBytes = static_cast<std::size_t>(tightRow);
        for (UINT y = 0; y < height_; ++y)
        {
            const BYTE* row = src + static_cast<std::size_t>(y) *
                static_cast<std::size_t>(footprint.RowPitch);
            for (std::size_t b = 0; b < rowBytes; ++b)
                dst[static_cast<std::size_t>(y) * rowBytes + b] = row[b];
        }

        const D3D12_RANGE wrote{ 0, 0 }; // CPU never writes readbacks
        readback->Unmap(0, &wrote);
        return S_OK;
    }

    // Owned textures plus present readbacks. Never counts the
    // caller-owned ID texture or any descriptor heap.
    UINT64 targetCount() const
    {
        UINT64 count = 0;
        for (unsigned i = 0; i < kPlaneCount; ++i)
        {
            if (textures_[i])
                ++count;
            if (readbacks_[i])
                ++count;
        }
        return count;
    }

    // Releases everything owned. Call only while the queue is idle for
    // this instance. Idempotent.
    void reset()
    {
        invalidate();
    }

private:
    static UINT pixelBytes(unsigned plane)
    {
        // Albedo RGBA8; position/accum/scene RGBA16F.
        return plane == 0 ? 4u : 8u;
    }

    static DXGI_FORMAT planeFormat(unsigned plane)
    {
        switch (plane)
        {
        case 0: return DXGI_FORMAT_R8G8B8A8_UNORM;
        case 1: // oct xy, depth z, packed hemi/material w
        case 2: // light accumulator
        case 3: return DXGI_FORMAT_R16G16B16A16_FLOAT; // scene
        default: return DXGI_FORMAT_UNKNOWN;
        }
    }

    static D3D12_RESOURCE_DESC textureDesc(
        UINT width, UINT height, DXGI_FORMAT format)
    {
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = format;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        return desc;
    }

    static D3D12_RESOURCE_BARRIER transition(
        ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
        D3D12_RESOURCE_STATES after)
    {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = resource;
        barrier.Transition.StateBefore = before;
        barrier.Transition.StateAfter = after;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        return barrier;
    }

    static void copyToReadback(ID3D12GraphicsCommandList* list,
        ID3D12Resource* readback, const D3D12_SUBRESOURCE_FOOTPRINT& footprint,
        ID3D12Resource* source)
    {
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = readback;
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint.Offset = 0;
        dst.PlacedFootprint.Footprint = footprint;
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = source;
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    }

    HRESULT createPlanes(ID3D12Device* device, UINT width, UINT height)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        for (unsigned i = 0; i < kPlaneCount; ++i)
        {
            const DXGI_FORMAT format = planeFormat(i);
            const D3D12_RESOURCE_DESC desc = textureDesc(width, height, format);
            D3D12_CLEAR_VALUE clear{};
            clear.Format = format;
            const HRESULT hr = device->CreateCommittedResource(&heap,
                D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_RENDER_TARGET, &clear,
                IID_PPV_ARGS(&textures_[i]));
            if (FAILED(hr) || !textures_[i])
                return FAILED(hr) ? hr : E_FAIL;
        }
        D3D12_RESOURCE_DESC sky = textureDesc(width, height, planeFormat(3));
        sky.Flags = D3D12_RESOURCE_FLAG_NONE;
        const HRESULT skyHr = device->CreateCommittedResource(&heap,
            D3D12_HEAP_FLAG_NONE, &sky,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
            IID_PPV_ARGS(&skyCopy_));
        if (FAILED(skyHr) || !skyCopy_)
            return FAILED(skyHr) ? skyHr : E_FAIL;
        return S_OK;
    }

    HRESULT createHeaps(ID3D12Device* device)
    {
        D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{};
        rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        rtvDesc.NumDescriptors = kPlaneCount;
        HRESULT hr = device->CreateDescriptorHeap(&rtvDesc,
            IID_PPV_ARGS(&rtvHeap_));
        if (FAILED(hr) || !rtvHeap_)
            return FAILED(hr) ? hr : E_FAIL;

        D3D12_DESCRIPTOR_HEAP_DESC srvDesc{};
        srvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        srvDesc.NumDescriptors = kSrvCount;
        srvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = device->CreateDescriptorHeap(&srvDesc, IID_PPV_ARGS(&srvHeap_));
        if (FAILED(hr) || !srvHeap_)
            return FAILED(hr) ? hr : E_FAIL;

        rtvStride_ = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        srvStride_ = device->GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        if (rtvStride_ == 0 || srvStride_ == 0)
            return R5_UNEXPECTED;
        return S_OK;
    }

    void createViews(ID3D12Device* device)
    {
        D3D12_CPU_DESCRIPTOR_HANDLE rtvBase =
            rtvHeap_->GetCPUDescriptorHandleForHeapStart();
        for (unsigned i = 0; i < kPlaneCount; ++i)
        {
            D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvBase;
            handle.ptr += static_cast<SIZE_T>(rtvStride_ * i);
            D3D12_RENDER_TARGET_VIEW_DESC view{};
            view.Format = planeFormat(i);
            view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
            device->CreateRenderTargetView(textures_[i].Get(), &view, handle);
        }

        D3D12_CPU_DESCRIPTOR_HANDLE srvBase =
            srvHeap_->GetCPUDescriptorHandleForHeapStart();
        {
            D3D12_SHADER_RESOURCE_VIEW_DESC view{};
            view.Format = planeFormat(3);
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            view.Texture2D.MipLevels = 1;
            D3D12_CPU_DESCRIPTOR_HANDLE sky = srvBase;
            sky.ptr += static_cast<SIZE_T>(srvStride_) * kSkySrv;
            device->CreateShaderResourceView(skyCopy_.Get(), &view, sky);
        }
        {
            D3D12_SHADER_RESOURCE_VIEW_DESC view{};
            view.Format = DXGI_FORMAT_R32_UINT;
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            view.Texture2D.MipLevels = 1;
            device->CreateShaderResourceView(id_, &view, srvBase);
        }
        for (unsigned i = 0; i < kPlaneCount; ++i)
        {
            D3D12_CPU_DESCRIPTOR_HANDLE handle = srvBase;
            handle.ptr += static_cast<SIZE_T>(srvStride_ * (i + 1));
            D3D12_SHADER_RESOURCE_VIEW_DESC view{};
            view.Format = planeFormat(i);
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
            view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            view.Texture2D.MipLevels = 1;
            device->CreateShaderResourceView(textures_[i].Get(), &view, handle);
        }
        D3D12_SHADER_RESOURCE_VIEW_DESC nullShadow{};
        nullShadow.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
        nullShadow.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        nullShadow.Shader4ComponentMapping =
            D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        nullShadow.Texture2D.MipLevels = 1;
        for (unsigned i = 0; i < 3; ++i)
        {
            D3D12_CPU_DESCRIPTOR_HANDLE handle = srvBase;
            handle.ptr += static_cast<SIZE_T>(
                srvStride_ * (kShadowSrvStart + i));
            device->CreateShaderResourceView(nullptr, &nullShadow, handle);
        }
        nullShadow.Format = DXGI_FORMAT_R32_FLOAT;
        D3D12_CPU_DESCRIPTOR_HANDLE cameraDepth =
            srvHeap_->GetCPUDescriptorHandleForHeapStart();
        cameraDepth.ptr += static_cast<SIZE_T>(
            srvStride_ * kCameraDepthSrv);
        device->CreateShaderResourceView(nullptr, &nullShadow, cameraDepth);
        // N7 M4 local slots: initialized null depth array (t12, 80 slices)
        // and null cookies (t13, t15) so the heap is deterministic before
        // the first DeferredPass::record rewrites them.
        D3D12_SHADER_RESOURCE_VIEW_DESC nullLocalDepth{};
        nullLocalDepth.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
        nullLocalDepth.ViewDimension =
            D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        nullLocalDepth.Shader4ComponentMapping =
            D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        nullLocalDepth.Texture2DArray.MostDetailedMip = 0;
        nullLocalDepth.Texture2DArray.MipLevels = 1;
        nullLocalDepth.Texture2DArray.FirstArraySlice = 0;
        nullLocalDepth.Texture2DArray.ArraySize =
            level_local::kMaxVolumes;
        nullLocalDepth.Texture2DArray.PlaneSlice = 0;
        nullLocalDepth.Texture2DArray.ResourceMinLODClamp = 0.0f;
        D3D12_CPU_DESCRIPTOR_HANDLE localDepth =
            srvHeap_->GetCPUDescriptorHandleForHeapStart();
        localDepth.ptr += static_cast<SIZE_T>(
            srvStride_ * kLocalDepthSrv);
        device->CreateShaderResourceView(nullptr, &nullLocalDepth,
            localDepth);
        D3D12_SHADER_RESOURCE_VIEW_DESC nullCookie{};
        nullCookie.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        nullCookie.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        nullCookie.Shader4ComponentMapping =
            D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        nullCookie.Texture2D.MipLevels = 1;
        D3D12_CPU_DESCRIPTOR_HANDLE localCookie =
            srvHeap_->GetCPUDescriptorHandleForHeapStart();
        localCookie.ptr += static_cast<SIZE_T>(
            srvStride_ * kLocalCookieSrv);
        device->CreateShaderResourceView(nullptr, &nullCookie,
            localCookie);
        D3D12_CPU_DESCRIPTOR_HANDLE localCookie2 =
            srvHeap_->GetCPUDescriptorHandleForHeapStart();
        localCookie2.ptr += static_cast<SIZE_T>(
            srvStride_ * kLocalCookie2Srv);
        device->CreateShaderResourceView(nullptr, &nullCookie,
            localCookie2);
    }

    void refreshIdSrv(ID3D12Device* device)
    {
        if (!srvHeap_ || srvStride_ == 0)
            return;
        D3D12_CPU_DESCRIPTOR_HANDLE handle =
            srvHeap_->GetCPUDescriptorHandleForHeapStart();
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_R32_UINT;
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        view.Texture2D.MipLevels = 1;
        device->CreateShaderResourceView(id_, &view, handle);
    }

    HRESULT computeFootprints(ID3D12Device* device, UINT width, UINT height)
    {
        for (unsigned i = 0; i < kPlaneCount; ++i)
        {
            const D3D12_RESOURCE_DESC desc =
                textureDesc(width, height, planeFormat(i));
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT placed{};
            UINT rows = 0;
            UINT64 totalBytes = 0;
            device->GetCopyableFootprints(&desc, 0, 1, 0, &placed, &rows,
                nullptr, &totalBytes);
            const UINT64 tightRow = static_cast<UINT64>(desc.Width) *
                static_cast<UINT64>(pixelBytes(i));
            if (rows != desc.Height || totalBytes == 0 ||
                placed.Footprint.Width != desc.Width ||
                placed.Footprint.Height != desc.Height ||
                placed.Footprint.Depth != 1 ||
                placed.Footprint.RowPitch < tightRow)
            {
                return R5_UNEXPECTED;
            }
            footprints_[i] = placed.Footprint;
            readbackBytes_[i] = totalBytes;
        }
        return S_OK;
    }

    HRESULT ensureReadbacks(ID3D12Device* device)
    {
        for (unsigned i = 0; i < kPlaneCount; ++i)
        {
            if (readbacks_[i])
                continue;
            const UINT64 totalBytes = readbackBytes_[i];
            if (totalBytes == 0 || totalBytes > kMaxReadbackBytes)
                return E_INVALIDARG;
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_READBACK;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width = totalBytes;
            desc.Height = 1;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.Format = DXGI_FORMAT_UNKNOWN;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            const HRESULT hr = device->CreateCommittedResource(&heap,
                D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_COPY_DEST,
                nullptr, IID_PPV_ARGS(&readbacks_[i]));
            if (FAILED(hr) || !readbacks_[i])
                return FAILED(hr) ? hr : E_FAIL;
        }
        return S_OK;
    }

    void releaseOwned()
    {
        for (unsigned i = 0; i < kPlaneCount; ++i)
        {
            textures_[i].Reset();
            readbacks_[i].Reset();
            footprints_[i] = D3D12_SUBRESOURCE_FOOTPRINT{};
            readbackBytes_[i] = 0;
        }
        skyCopy_.Reset();
        rtvHeap_.Reset();
        srvHeap_.Reset();
        rtvStride_ = 0;
        srvStride_ = 0;
    }

    // Drops every owned resource and all bound state. The object accepts
    // no capture() or read() until the next successful ensure().
    void invalidate()
    {
        releaseOwned();
        id_ = nullptr;
        width_ = height_ = 0;
        sampled_ = false;
        sized_ = false;
        captured_ = false;
    }

    Microsoft::WRL::ComPtr<ID3D12Resource> textures_[kPlaneCount];
    Microsoft::WRL::ComPtr<ID3D12Resource> skyCopy_;
    Microsoft::WRL::ComPtr<ID3D12Resource> readbacks_[kPlaneCount];
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap_;
    D3D12_SUBRESOURCE_FOOTPRINT footprints_[kPlaneCount]{};
    UINT64 readbackBytes_[kPlaneCount]{};
    ID3D12Resource* id_ = nullptr; // non-owned; caller keeps it alive
    UINT width_ = 0;
    UINT height_ = 0;
    UINT rtvStride_ = 0;
    UINT srvStride_ = 0;
    bool sampled_ = false;
    bool sized_ = false;
    bool captured_ = false;
};

} // namespace r5::native
