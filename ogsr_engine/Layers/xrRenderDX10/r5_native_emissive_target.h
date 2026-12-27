#pragma once

// r5_native_emissive_target.h - N7 M4 emissive and bloom target with readbacks.
//
// Author - Claude Haiku 5.5 (Anthropic, Claude Code).
//
// One EmissiveTarget is owned per retired slot and view. prepare() runs only
// after the caller has retired the slot. It borrows the accumulation target
// (accum) until the next prepare() or invalidate(); it never owns or copies it.
//
// The main view owns a same-size R8G8B8A8_UNORM bloom target (optimized clear
// to black, alpha 0, created in RENDER_TARGET state) with its own CPU RTV heap.
// The pip view owns no bloom target: bloomRtv() and bloom() return zero and
// nullptr.
//
// When sampled, captureDirect() records a copy of accum and captureBloom()
// records a copy of bloom, each as RT -> COPY_SOURCE -> RT into its own
// independent readback. Captures are recorded even when no emissive draw ran.
// No queue or device work is issued here. readDirect()/readBloom() map a
// readback only after the caller has retired it and return tightly packed
// rows. invalidate() disarms the target and keeps its resources; reset()
// releases everything and must run at idle.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

#include "r5_native_fail.h"

namespace r5::native
{

class EmissiveTarget
{
public:
    static constexpr UINT kMaxDimension = 16384;
    static constexpr UINT64 kMaxPixels = 33554432;
    // kMaxPixels at 8 bytes per pixel plus up to 255 pad bytes per row.
    static constexpr UINT64 kMaxReadbackBytes =
        256ull * 1024ull * 1024ull + 256ull * 16384ull;

    EmissiveTarget() = default;
    EmissiveTarget(const EmissiveTarget&) = delete;
    EmissiveTarget& operator=(const EmissiveTarget&) = delete;
    EmissiveTarget(EmissiveTarget&& other) noexcept
    {
        takeFrom(other);
    }
    EmissiveTarget& operator=(EmissiveTarget&& other) noexcept
    {
        if (this != &other)
        {
            reset();
            takeFrom(other);
        }
        return *this;
    }
    ~EmissiveTarget() = default;

    // Caller must have retired the previous slot. Returns E_UNEXPECTED when
    // the device differs from the one that owns existing resources; call
    // reset() at idle first in that case.
    HRESULT prepare(ID3D12Device* device, ID3D12Resource* accum, bool pip,
        bool sampled) noexcept
    {
        invalidate();
        if (device == nullptr || accum == nullptr)
            return E_INVALIDARG;
        if (device_ != nullptr && device_ != device)
            return R5_UNEXPECTED;
        device_ = device;
        try
        {
            const D3D12_RESOURCE_DESC accumDesc = accum->GetDesc();
            if (!isValidAccum(accumDesc))
                return E_INVALIDARG;

            const UINT width = static_cast<UINT>(accumDesc.Width);
            const UINT height = accumDesc.Height;
            if (width_ != width || height_ != height)
            {
                // Idle resize: the caller has retired every use of these.
                bloomRtv_ = {};
                rtvHeap_.Reset();
                bloomTexture_.Reset();
                direct_ = Readback{};
                bloomReadback_ = Readback{};
                width_ = width;
                height_ = height;
            }

            const D3D12_RESOURCE_DESC bloomDesc = makeBloomDesc(width, height);
            if (pip)
            {
                bloomRtv_ = {};
                rtvHeap_.Reset();
                bloomTexture_.Reset();
                bloomReadback_ = Readback{};
            }
            else
            {
                const HRESULT hr = ensureBloom(device, bloomDesc);
                if (FAILED(hr))
                    return hr;
            }

            if (sampled)
            {
                HRESULT hr = ensureReadback(device, accumDesc, 8, direct_);
                if (FAILED(hr))
                    return hr;
                if (!pip)
                {
                    hr = ensureReadback(device, bloomDesc, 4, bloomReadback_);
                    if (FAILED(hr))
                        return hr;
                }
            }
            else
            {
                direct_ = Readback{};
                bloomReadback_ = Readback{};
            }

            accum_ = accum;
            pip_ = pip;
            sampled_ = sampled;
            valid_ = true;
            return S_OK;
        }
        catch (...)
        {
            invalidate();
            return E_FAIL;
        }
    }

    // Records RT -> COPY_SOURCE -> RT of accum into the direct readback. Fails
    // when not prepared, unsampled or invalidated.
    HRESULT captureDirect(ID3D12GraphicsCommandList* list) noexcept
    {
        direct_.captured = false;
        if (list == nullptr)
            return E_INVALIDARG;
        if (!valid_ || !sampled_ || accum_ == nullptr || !direct_.buffer)
            return R5_UNEXPECTED;
        recordCopy(list, accum_, direct_);
        direct_.captured = true;
        return S_OK;
    }

    // Records RT -> COPY_SOURCE -> RT of bloom into the bloom readback. Fails
    // for the pip view, unsampled, or when not prepared or invalidated.
    HRESULT captureBloom(ID3D12GraphicsCommandList* list) noexcept
    {
        bloomReadback_.captured = false;
        if (list == nullptr)
            return E_INVALIDARG;
        if (!valid_ || !sampled_ || pip_ || !bloomTexture_ ||
            !bloomReadback_.buffer)
        {
            return R5_UNEXPECTED;
        }
        recordCopy(list, bloomTexture_.Get(), bloomReadback_);
        bloomReadback_.captured = true;
        return S_OK;
    }

    // Caller must have retired the captured copy. Returns tight rows.
    HRESULT readDirect(std::vector<std::uint8_t>& out) const noexcept
    {
        return readRows(direct_, DXGI_FORMAT_R16G16B16A16_FLOAT, 8, out);
    }

    // Caller must have retired the captured copy. Returns tight rows.
    HRESULT readBloom(std::vector<std::uint8_t>& out) const noexcept
    {
        return readRows(bloomReadback_, DXGI_FORMAT_R8G8B8A8_UNORM, 4, out);
    }

    // Zero for the pip view, or when no bloom target is ready.
    D3D12_CPU_DESCRIPTOR_HANDLE bloomRtv() const noexcept
    {
        return bloomReady() ? bloomRtv_ : D3D12_CPU_DESCRIPTOR_HANDLE{};
    }

    // nullptr for the pip view, or when no bloom target is ready. Not owned.
    ID3D12Resource* bloom() const noexcept
    {
        return bloomReady() ? bloomTexture_.Get() : nullptr;
    }

    // Disarms the target and drops the borrowed accum. Keeps all resources.
    void invalidate() noexcept
    {
        accum_ = nullptr;
        valid_ = false;
        direct_.captured = false;
        bloomReadback_.captured = false;
    }

    // Releases every resource. Caller must ensure the GPU is idle.
    void reset() noexcept
    {
        invalidate();
        bloomRtv_ = {};
        rtvHeap_.Reset();
        bloomTexture_.Reset();
        direct_ = Readback{};
        bloomReadback_ = Readback{};
        device_ = nullptr;
        width_ = 0;
        height_ = 0;
        pip_ = false;
        sampled_ = false;
    }

    // Owned textures and readbacks. The RTV descriptor heap is not counted.
    UINT64 targetCount() const noexcept
    {
        UINT64 count = 0;
        if (bloomTexture_)
            ++count;
        if (direct_.buffer)
            ++count;
        if (bloomReadback_.buffer)
            ++count;
        return count;
    }

private:
    struct Readback
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> buffer;
        D3D12_SUBRESOURCE_FOOTPRINT footprint{};
        UINT64 totalBytes = 0;
        bool captured = false;
    };

    void takeFrom(EmissiveTarget& other) noexcept
    {
        device_ = other.device_;
        accum_ = other.accum_;
        bloomTexture_ = std::move(other.bloomTexture_);
        rtvHeap_ = std::move(other.rtvHeap_);
        bloomRtv_ = other.bloomRtv_;
        direct_ = std::move(other.direct_);
        bloomReadback_ = std::move(other.bloomReadback_);
        width_ = other.width_;
        height_ = other.height_;
        pip_ = other.pip_;
        sampled_ = other.sampled_;
        valid_ = other.valid_;
        other.reset();
    }

    bool bloomReady() const noexcept
    {
        return valid_ && !pip_ && bloomTexture_ && rtvHeap_;
    }

    static bool isValidAccum(const D3D12_RESOURCE_DESC& desc) noexcept
    {
        if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
            desc.Width == 0 || desc.Width > kMaxDimension ||
            desc.Height == 0 || desc.Height > kMaxDimension ||
            desc.DepthOrArraySize != 1 || desc.MipLevels != 1 ||
            desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT ||
            desc.SampleDesc.Count != 1 || desc.SampleDesc.Quality != 0 ||
            desc.Layout != D3D12_TEXTURE_LAYOUT_UNKNOWN ||
            !(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET))
        {
            return false;
        }
        const UINT64 pixels =
            desc.Width * static_cast<UINT64>(desc.Height);
        return pixels != 0 && pixels <= kMaxPixels;
    }

    static D3D12_RESOURCE_DESC makeBloomDesc(UINT width, UINT height) noexcept
    {
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = width;
        desc.Height = height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        return desc;
    }

    HRESULT ensureBloom(ID3D12Device* device,
        const D3D12_RESOURCE_DESC& desc) noexcept
    {
        if (bloomTexture_ && rtvHeap_)
            return S_OK;
        bloomRtv_ = {};
        rtvHeap_.Reset();
        bloomTexture_.Reset();

        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_CLEAR_VALUE clear{};
        clear.Format = desc.Format;
        Microsoft::WRL::ComPtr<ID3D12Resource> texture;
        HRESULT hr = device->CreateCommittedResource(&heap,
            D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_RENDER_TARGET, &clear,
            IID_PPV_ARGS(&texture));
        if (FAILED(hr) || !texture)
            return FAILED(hr) ? hr : E_FAIL;

        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heapDesc.NumDescriptors = 1;
        Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtv;
        hr = device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&rtv));
        if (FAILED(hr) || !rtv)
            return FAILED(hr) ? hr : E_FAIL;

        const D3D12_CPU_DESCRIPTOR_HANDLE handle =
            rtv->GetCPUDescriptorHandleForHeapStart();
        device->CreateRenderTargetView(texture.Get(), nullptr, handle);
        bloomTexture_ = std::move(texture);
        rtvHeap_ = std::move(rtv);
        bloomRtv_ = handle;
        return S_OK;
    }

    static HRESULT ensureReadback(ID3D12Device* device,
        const D3D12_RESOURCE_DESC& desc, UINT bytesPerPixel,
        Readback& rb) noexcept
    {
        if (rb.buffer)
            return S_OK;

        D3D12_PLACED_SUBRESOURCE_FOOTPRINT placed{};
        UINT rows = 0;
        UINT64 rowBytes = 0;
        UINT64 totalBytes = 0;
        device->GetCopyableFootprints(
            &desc, 0, 1, 0, &placed, &rows, &rowBytes, &totalBytes);
        const UINT64 tightRow =
            static_cast<UINT64>(desc.Width) * bytesPerPixel;
        if (rows != desc.Height || rowBytes != tightRow ||
            placed.Footprint.Format != desc.Format ||
            placed.Footprint.Width != desc.Width ||
            placed.Footprint.Height != desc.Height ||
            placed.Footprint.Depth != 1 ||
            placed.Footprint.RowPitch < tightRow || totalBytes == 0 ||
            totalBytes > kMaxReadbackBytes ||
            totalBytes > std::numeric_limits<SIZE_T>::max())
        {
            return R5_UNEXPECTED;
        }

        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC bufferDesc{};
        bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bufferDesc.Width = totalBytes;
        bufferDesc.Height = 1;
        bufferDesc.DepthOrArraySize = 1;
        bufferDesc.MipLevels = 1;
        bufferDesc.Format = DXGI_FORMAT_UNKNOWN;
        bufferDesc.SampleDesc.Count = 1;
        bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        Microsoft::WRL::ComPtr<ID3D12Resource> fresh;
        const HRESULT hr = device->CreateCommittedResource(&heap,
            D3D12_HEAP_FLAG_NONE, &bufferDesc,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&fresh));
        if (FAILED(hr) || !fresh)
            return FAILED(hr) ? hr : E_FAIL;

        rb.buffer = std::move(fresh);
        rb.footprint = placed.Footprint;
        rb.totalBytes = totalBytes;
        rb.captured = false;
        return S_OK;
    }

    static void recordCopy(ID3D12GraphicsCommandList* list,
        ID3D12Resource* source, const Readback& rb) noexcept
    {
        const D3D12_RESOURCE_BARRIER enter = transition(source,
            D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->ResourceBarrier(1, &enter);

        D3D12_TEXTURE_COPY_LOCATION destination{};
        destination.pResource = rb.buffer.Get();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        destination.PlacedFootprint.Footprint = rb.footprint;
        D3D12_TEXTURE_COPY_LOCATION copySource{};
        copySource.pResource = source;
        copySource.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        copySource.SubresourceIndex = 0;
        list->CopyTextureRegion(&destination, 0, 0, 0, &copySource, nullptr);

        const D3D12_RESOURCE_BARRIER leave = transition(source,
            D3D12_RESOURCE_STATE_COPY_SOURCE,
            D3D12_RESOURCE_STATE_RENDER_TARGET);
        list->ResourceBarrier(1, &leave);
    }

    HRESULT readRows(const Readback& rb, DXGI_FORMAT format,
        UINT64 bytesPerPixel, std::vector<std::uint8_t>& out) const noexcept
    {
        if (!rb.captured || !rb.buffer || width_ == 0 || height_ == 0)
            return R5_UNEXPECTED;
        try
        {
            const UINT64 tightRow = static_cast<UINT64>(width_) * bytesPerPixel;
            const UINT64 tightBytes = tightRow * height_;
            const D3D12_SUBRESOURCE_FOOTPRINT& fp = rb.footprint;
            const UINT64 totalBytes = rb.totalBytes;
            if (tightBytes == 0 || tightBytes > kMaxReadbackBytes ||
                tightBytes > std::numeric_limits<std::size_t>::max() ||
                totalBytes == 0 || totalBytes > kMaxReadbackBytes ||
                totalBytes > std::numeric_limits<SIZE_T>::max() ||
                fp.Format != format || fp.Width != width_ ||
                fp.Height != height_ || fp.Depth != 1 ||
                fp.RowPitch < tightRow)
            {
                return R5_UNEXPECTED;
            }
            // RowPitch is 32-bit and height is capped, so this cannot overflow.
            const UINT64 lastRowEnd =
                static_cast<UINT64>(fp.RowPitch) * (height_ - 1) + tightRow;
            if (lastRowEnd > totalBytes)
                return R5_UNEXPECTED;

            std::vector<std::uint8_t> bytes;
            bytes.resize(static_cast<std::size_t>(tightBytes));

            const D3D12_RANGE readRange{
                0, static_cast<SIZE_T>(totalBytes),
            };
            void* cpu = nullptr;
            const HRESULT hr = rb.buffer->Map(0, &readRange, &cpu);
            if (FAILED(hr))
                return hr;
            if (cpu == nullptr)
            {
                const D3D12_RANGE none{ 0, 0 };
                rb.buffer->Unmap(0, &none);
                return E_FAIL;
            }

            const BYTE* source = static_cast<const BYTE*>(cpu);
            const std::size_t rowBytes = static_cast<std::size_t>(tightRow);
            const std::size_t pitch = static_cast<std::size_t>(fp.RowPitch);
            for (UINT y = 0; y < height_; ++y)
            {
                std::memcpy(bytes.data() + static_cast<std::size_t>(y) * rowBytes,
                    source + static_cast<std::size_t>(y) * pitch, rowBytes);
            }
            const D3D12_RANGE wrote{ 0, 0 };
            rb.buffer->Unmap(0, &wrote);
            out.swap(bytes);
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    static D3D12_RESOURCE_BARRIER transition(ID3D12Resource* resource,
        D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) noexcept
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

    Microsoft::WRL::ComPtr<ID3D12Resource> bloomTexture_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_;
    D3D12_CPU_DESCRIPTOR_HANDLE bloomRtv_{};
    Readback direct_;
    Readback bloomReadback_;
    ID3D12Device* device_ = nullptr;
    ID3D12Resource* accum_ = nullptr;
    UINT width_ = 0;
    UINT height_ = 0;
    bool pip_ = false;
    bool sampled_ = false;
    bool valid_ = false;
};

} // namespace r5::native
