#pragma once

// r5_native_fx_capture.h - N7 M4 deferred effects sampling.
//
// Author - mai-code-2 (GitHub Copilot, T3 Code).
//
// One FxCapture is owned per retired target and view. prepare() runs only
// after slot retirement and lazily creates three independent RGBA16F
// readbacks for the sampled -level_fx Scene plane. capture() records
// completed RT -> COPY_SOURCE -> RT copies in pass-boundary order. No
// resource is released by a failed record; reset() owns idle release.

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

namespace r5::native
{

class FxCapture
{
public:
    enum class Stage : unsigned
    {
        Lit = 0,
        Transparent = 1,
        BloomInput = 2,
        Count = 3,
    };

    static constexpr UINT kMaxDimension = 16384;
    static constexpr UINT64 kMaxPixels = 33554432;
    static constexpr UINT64 kMaxReadbackBytes =
        256ull * 1024ull * 1024ull + 256ull * 16384ull;
    static constexpr unsigned kStageCount =
        static_cast<unsigned>(Stage::Count);

    FxCapture() = default;
    FxCapture(const FxCapture&) = delete;
    FxCapture& operator=(const FxCapture&) = delete;
    FxCapture(FxCapture&& other) noexcept
    {
        *this = std::move(other);
    }
    FxCapture& operator=(FxCapture&& other) noexcept
    {
        if (this != &other)
        {
            for (unsigned i = 0; i < kStageCount; ++i)
            {
                readbacks_[i] = std::move(other.readbacks_[i]);
                footprints_[i] = other.footprints_[i];
                readbackBytes_[i] = other.readbackBytes_[i];
                captured_[i] = other.captured_[i];
            }
            device_ = other.device_;
            scene_ = other.scene_;
            width_ = other.width_;
            height_ = other.height_;
            other.reset();
        }
        return *this;
    }
    ~FxCapture() = default;

    HRESULT prepare(ID3D12Device* device, ID3D12Resource* scene) noexcept
    {
        invalidate();
        if (device == nullptr || scene == nullptr)
            return E_INVALIDARG;
        if (device_ != nullptr && device_ != device)
            return E_UNEXPECTED;
        try
        {
            const D3D12_RESOURCE_DESC desc = scene->GetDesc();
            if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
                desc.Width == 0 || desc.Width > kMaxDimension ||
                desc.Height == 0 || desc.Height > kMaxDimension ||
                desc.DepthOrArraySize != 1 || desc.MipLevels != 1 ||
                desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT ||
                desc.SampleDesc.Count != 1 || desc.SampleDesc.Quality != 0 ||
                desc.Layout != D3D12_TEXTURE_LAYOUT_UNKNOWN ||
                !(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET))
            {
                return E_INVALIDARG;
            }
            const UINT64 pixels =
                desc.Width * static_cast<UINT64>(desc.Height);
            if (pixels == 0 || pixels > kMaxPixels)
                return E_INVALIDARG;
            const UINT width = static_cast<UINT>(desc.Width);
            const UINT height = desc.Height;
            if (readbacks_[0] && readbacks_[1] && readbacks_[2] &&
                width_ == width && height_ == height)
            {
                scene_ = scene;
                device_ = device;
                return S_OK;
            }

            D3D12_PLACED_SUBRESOURCE_FOOTPRINT placed{};
            UINT rows = 0;
            UINT64 rowBytes = 0;
            UINT64 totalBytes = 0;
            device->GetCopyableFootprints(
                &desc, 0, 1, 0, &placed, &rows, &rowBytes, &totalBytes);
            const UINT64 tightRow = static_cast<UINT64>(width) * 8ull;
            if (rows != height || rowBytes != tightRow ||
                placed.Footprint.Format !=
                    DXGI_FORMAT_R16G16B16A16_FLOAT ||
                placed.Footprint.Width != width ||
                placed.Footprint.Height != height ||
                placed.Footprint.Depth != 1 ||
                placed.Footprint.RowPitch < tightRow ||
                totalBytes == 0 || totalBytes > kMaxReadbackBytes ||
                totalBytes > std::numeric_limits<SIZE_T>::max())
            {
                return E_UNEXPECTED;
            }

            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_READBACK;
            D3D12_RESOURCE_DESC buffer{};
            buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            buffer.Width = totalBytes;
            buffer.Height = 1;
            buffer.DepthOrArraySize = 1;
            buffer.MipLevels = 1;
            buffer.Format = DXGI_FORMAT_UNKNOWN;
            buffer.SampleDesc.Count = 1;
            buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

            Microsoft::WRL::ComPtr<ID3D12Resource> fresh[kStageCount];
            for (unsigned i = 0; i < kStageCount; ++i)
            {
                const HRESULT hr = device->CreateCommittedResource(
                    &heap, D3D12_HEAP_FLAG_NONE, &buffer,
                    D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                    IID_PPV_ARGS(&fresh[i]));
                if (FAILED(hr) || !fresh[i])
                    return FAILED(hr) ? hr : E_FAIL;
            }
            for (unsigned i = 0; i < kStageCount; ++i)
            {
                readbacks_[i] = std::move(fresh[i]);
                footprints_[i] = placed.Footprint;
                readbackBytes_[i] = totalBytes;
            }
            device_ = device;
            scene_ = scene;
            width_ = width;
            height_ = height;
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    HRESULT capture(ID3D12GraphicsCommandList* list) noexcept
    {
        invalidateCapture();
        if (list == nullptr || device_ == nullptr || scene_ == nullptr)
            return E_INVALIDARG;
        for (unsigned i = 0; i < kStageCount; ++i)
        {
            if (!readbacks_[i] || readbackBytes_[i] == 0)
                return E_UNEXPECTED;
        }

        // 1. Lit boundary.
        copyOne(list, 0);
        // Future transparent pass insertion point (between Lit and
        // Transparent).
        // 2. Transparent boundary.
        copyOne(list, 1);
        // Future distortion pass insertion point (between Transparent and
        // BloomInput).
        // 3. Bloom-input boundary.
        copyOne(list, 2);
        // Future bloom pass insertion point (after BloomInput).

        for (unsigned i = 0; i < kStageCount; ++i)
            captured_[i] = true;
        return S_OK;
    }

    HRESULT read(Stage stage, std::vector<std::uint8_t>& out) const noexcept
    {
        const unsigned index = static_cast<unsigned>(stage);
        if (index >= kStageCount)
            return E_INVALIDARG;
        if (!captured_[index] || !readbacks_[index] || width_ == 0 ||
            height_ == 0)
        {
            return E_UNEXPECTED;
        }
        try
        {
            const UINT64 tightRow = static_cast<UINT64>(width_) * 8ull;
            const UINT64 tightBytes = tightRow * static_cast<UINT64>(height_);
            const D3D12_SUBRESOURCE_FOOTPRINT& footprint = footprints_[index];
            const UINT64 totalBytes = readbackBytes_[index];
            if (tightBytes == 0 || tightBytes > kMaxReadbackBytes ||
                tightBytes > std::numeric_limits<std::size_t>::max() ||
                footprint.Format != DXGI_FORMAT_R16G16B16A16_FLOAT ||
                footprint.Width != width_ || footprint.Height != height_ ||
                footprint.Depth != 1 || footprint.RowPitch < tightRow ||
                totalBytes == 0 || totalBytes > kMaxReadbackBytes ||
                totalBytes > std::numeric_limits<SIZE_T>::max())
            {
                return E_UNEXPECTED;
            }

            std::vector<std::uint8_t> bytes;
            bytes.resize(static_cast<std::size_t>(tightBytes));
            const D3D12_RANGE readRange{
                0, static_cast<SIZE_T>(totalBytes),
            };
            void* cpu = nullptr;
            const HRESULT hr = readbacks_[index]->Map(0, &readRange, &cpu);
            if (FAILED(hr) || cpu == nullptr)
                return FAILED(hr) ? hr : E_FAIL;
            const BYTE* source = static_cast<const BYTE*>(cpu);
            const std::size_t rowBytes = static_cast<std::size_t>(tightRow);
            for (UINT y = 0; y < height_; ++y)
            {
                std::memcpy(bytes.data() +
                    static_cast<std::size_t>(y) * rowBytes,
                    source + static_cast<std::size_t>(y) *
                        static_cast<std::size_t>(footprint.RowPitch),
                    rowBytes);
            }
            const D3D12_RANGE wrote{ 0, 0 };
            readbacks_[index]->Unmap(0, &wrote);
            out.swap(bytes);
            return S_OK;
        }
        catch (...)
        {
            return E_FAIL;
        }
    }

    void invalidate() noexcept
    {
        invalidateCapture();
        scene_ = nullptr;
    }

    void reset() noexcept
    {
        for (unsigned i = 0; i < kStageCount; ++i)
        {
            readbacks_[i].Reset();
            footprints_[i] = D3D12_SUBRESOURCE_FOOTPRINT{};
            readbackBytes_[i] = 0;
            captured_[i] = false;
        }
        device_ = nullptr;
        scene_ = nullptr;
        width_ = 0;
        height_ = 0;
    }

    UINT64 targetCount() const noexcept
    {
        UINT64 count = 0;
        for (unsigned i = 0; i < kStageCount; ++i)
            if (readbacks_[i])
                ++count;
        return count;
    }

private:
    void invalidateCapture() noexcept
    {
        for (unsigned i = 0; i < kStageCount; ++i)
            captured_[i] = false;
    }

    void copyOne(ID3D12GraphicsCommandList* list, unsigned index) noexcept
    {
        const D3D12_RESOURCE_BARRIER enter = transition(
            scene_, D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->ResourceBarrier(1, &enter);

        D3D12_TEXTURE_COPY_LOCATION destination{};
        destination.pResource = readbacks_[index].Get();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        destination.PlacedFootprint.Footprint = footprints_[index];
        D3D12_TEXTURE_COPY_LOCATION source{};
        source.pResource = scene_;
        source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        list->CopyTextureRegion(
            &destination, 0, 0, 0, &source, nullptr);

        const D3D12_RESOURCE_BARRIER leave = transition(
            scene_, D3D12_RESOURCE_STATE_COPY_SOURCE,
            D3D12_RESOURCE_STATE_RENDER_TARGET);
        list->ResourceBarrier(1, &leave);
    }

    static D3D12_RESOURCE_BARRIER transition(
        ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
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

    Microsoft::WRL::ComPtr<ID3D12Resource> readbacks_[kStageCount];
    D3D12_SUBRESOURCE_FOOTPRINT footprints_[kStageCount]{};
    UINT64 readbackBytes_[kStageCount]{};
    bool captured_[kStageCount]{};
    ID3D12Device* device_ = nullptr;
    ID3D12Resource* scene_ = nullptr;
    UINT width_ = 0;
    UINT height_ = 0;
};

} // namespace r5::native
