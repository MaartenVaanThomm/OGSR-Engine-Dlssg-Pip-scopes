#pragma once

// r5_native_textures.h - native level texture upload backend ("r5").
//
// Header-only, standalone implementation. No PCH or engine types. The
// caller borrows the direct queue and monotonic fence from r5_device.cpp.
// Each image is copied into a persistent default-heap texture and read
// back synchronously before its SRV becomes available to later native code.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "../../Include/r5_audit.h"
#include "../../Include/r5_timing.h"
#include "../../Include/level_texture.h"
#include "../../Include/level_texture_anim.h"
#include "r5_native_frames.h"

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

#include "r5_native_fail.h"

namespace r5::native
{

class TextureUpload
{
public:
    // 16384x16384 RGBA16F with its complete mip chain fits below 3 GiB.
    static constexpr UINT64 kMaxTransferBytes =
        3ull * 1024ull * 1024ull * 1024ull;

    TextureUpload() = default;
    ~TextureUpload() { reset(); }

    TextureUpload(const TextureUpload&) = delete;
    TextureUpload& operator=(const TextureUpload&) = delete;

    HRESULT begin(ID3D12Device* device, UINT count,
        const level_texture::Sampler& sampler)
    {
        if (device == nullptr)
            return E_POINTER;
        if (initialized_)
            return R5_UNEXPECTED;
        if (count == 0)
            return E_INVALIDARG;
        if (sampler.anisotropy < 1 || sampler.anisotropy > 16 ||
            !std::isfinite(sampler.mipBias) || sampler.mipBias < -3.f ||
            sampler.mipBias > 3.f)
        {
            return E_INVALIDARG;
        }
        if (FAILED(brokenHr_))
            return brokenHr_;

        reset();
        HRESULT hr = device->CreateCommandAllocator(
            D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator_));
        if (FAILED(hr))
        {
            reset();
            return hr;
        }
        hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
            allocator_.Get(), nullptr, IID_PPV_ARGS(&list_));
        if (FAILED(hr))
        {
            reset();
            return hr;
        }
        hr = list_->Close();
        if (FAILED(hr))
        {
            reset();
            return hr;
        }

        try
        {
            entries_.resize(count);
        }
        catch (...)
        {
            reset();
            return E_OUTOFMEMORY;
        }

        if (count != 0)
        {
            D3D12_DESCRIPTOR_HEAP_DESC srvHeap{};
            srvHeap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
            srvHeap.NumDescriptors = count;
            srvHeap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
            hr = device->CreateDescriptorHeap(&srvHeap, IID_PPV_ARGS(&srvHeap_));
            if (FAILED(hr))
            {
                reset();
                return hr;
            }
            srvStride_ = device->GetDescriptorHandleIncrementSize(
                D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
            if (srvStride_ == 0)
            {
                reset();
                return E_FAIL;
            }
        }

        D3D12_DESCRIPTOR_HEAP_DESC samplerHeap{};
        samplerHeap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
        samplerHeap.NumDescriptors = 1;
        samplerHeap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        hr = device->CreateDescriptorHeap(&samplerHeap, IID_PPV_ARGS(&samplerHeap_));
        if (FAILED(hr))
        {
            reset();
            return hr;
        }

        D3D12_SAMPLER_DESC desc{};
        desc.Filter = D3D12_FILTER_ANISOTROPIC;
        desc.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        desc.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        desc.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
        desc.MipLODBias = sampler.mipBias;
        desc.MaxAnisotropy = sampler.anisotropy;
        desc.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        desc.BorderColor[0] = 1.f;
        desc.BorderColor[1] = 1.f;
        desc.BorderColor[2] = 1.f;
        desc.BorderColor[3] = 1.f;
        desc.MinLOD = -D3D12_FLOAT32_MAX;
        desc.MaxLOD = D3D12_FLOAT32_MAX;
        device->CreateSampler(&desc,
            samplerHeap_->GetCPUDescriptorHandleForHeapStart());

        initialized_ = true;
        active_ = true;
        sealed_ = false;
        sampler_ = sampler;
        return S_OK;
    }

    HRESULT upload(ID3D12Device* device, ID3D12CommandQueue* queue,
        ID3D12Fence* fence, HANDLE fenceEvent, UINT64& fenceNext,
        const level_texture::Image& image, UINT64& verifiedHash)
    {
        r5_timing::Span span("level_texture_upload");
        verifiedHash = 0;
        if (device == nullptr || queue == nullptr || fence == nullptr ||
            fenceEvent == nullptr)
        {
            return poison(E_POINTER);
        }
        if (!initialized_ || !active_ || sealed_)
            return R5_UNEXPECTED;
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (image.id >= entries_.size() || entries_[image.id].resource)
            return poison(E_INVALIDARG);
        if (fenceNext == 0 || fenceNext == UINT64_MAX)
            return poison(E_INVALIDARG);

        UINT64 activeBytes = 0;
        UINT64 sourceHash = 0;
        if (!level_texture::inspect(image, activeBytes, sourceHash) ||
            activeBytes == 0 || image.mips.empty() ||
            image.mips.size() > 16)
        {
            return poison(E_INVALIDARG);
        }

        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = image.width;
        desc.Height = image.height;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = static_cast<UINT16>(image.mips.size());
        desc.Format = ToDxgi(image.format);
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        if (desc.Format == DXGI_FORMAT_UNKNOWN)
            return poison(E_INVALIDARG);

        std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> footprints;
        std::vector<UINT> rows;
        std::vector<UINT64> rowBytes;
        UINT64 transferBytes = 0;
        try
        {
            footprints.resize(image.mips.size());
            rows.resize(image.mips.size());
            rowBytes.resize(image.mips.size());
        }
        catch (...)
        {
            return poison(E_OUTOFMEMORY);
        }

        device->GetCopyableFootprints(
            &desc, 0, static_cast<UINT>(image.mips.size()), 0,
            footprints.data(), rows.data(), rowBytes.data(), &transferBytes);
        if (transferBytes == 0 || transferBytes > kMaxTransferBytes ||
            transferBytes > static_cast<UINT64>(
                (std::numeric_limits<SIZE_T>::max)()))
        {
            return poison(E_INVALIDARG);
        }

        for (size_t i = 0; i < image.mips.size(); ++i)
        {
            UINT32 expectedRowBytes = 0;
            UINT32 expectedRows = 0;
            const bool compressed = IsCompressed(image.format);
            const UINT footprintWidth = compressed
                ? ((image.mips[i].width + 3u) & ~3u)
                : image.mips[i].width;
            const UINT footprintHeight = compressed
                ? ((image.mips[i].height + 3u) & ~3u)
                : image.mips[i].height;
            if (!level_texture::layout(
                    image.format, image.mips[i].width,
                    image.mips[i].height, expectedRowBytes, expectedRows) ||
                footprints[i].Footprint.Format != desc.Format ||
                footprints[i].Footprint.Width != footprintWidth ||
                footprints[i].Footprint.Height != footprintHeight ||
                footprints[i].Footprint.Depth != 1 ||
                rows[i] == 0 || expectedRows == 0 ||
                rows[i] != expectedRows || rowBytes[i] != expectedRowBytes ||
                rowBytes[i] == 0 ||
                footprints[i].Footprint.RowPitch <
                    static_cast<UINT>(rowBytes[i]) ||
                (footprints[i].Footprint.RowPitch %
                    D3D12_TEXTURE_DATA_PITCH_ALIGNMENT) != 0)
            {
                return poison(E_INVALIDARG);
            }
            if (footprints[i].Offset > transferBytes)
                return poison(E_INVALIDARG);
            const UINT64 rowExtent =
                static_cast<UINT64>(rows[i] - 1) *
                footprints[i].Footprint.RowPitch + rowBytes[i];
            if (rowExtent > transferBytes - footprints[i].Offset)
            {
                return poison(E_INVALIDARG);
            }
        }

        D3D12_HEAP_PROPERTIES defaultHeap{};
        defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
        HRESULT hr = device->CreateCommittedResource(
            &defaultHeap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
            IID_PPV_ARGS(&pendingTexture_));
        if (FAILED(hr))
            return poison(hr);
        hr = CreateTransfer(device, D3D12_HEAP_TYPE_UPLOAD, transferBytes,
            D3D12_RESOURCE_STATE_GENERIC_READ, &pendingUpload_);
        if (FAILED(hr))
            return poison(hr);
        hr = CreateTransfer(device, D3D12_HEAP_TYPE_READBACK, transferBytes,
            D3D12_RESOURCE_STATE_COPY_DEST, &pendingReadback_);
        if (FAILED(hr))
            return poison(hr);

        const D3D12_RANGE noRead{ 0, 0 };
        hr = pendingUpload_->Map(0, &noRead, &pendingUploadCpu_);
        if (FAILED(hr))
            return poison(hr);
        std::memset(pendingUploadCpu_, 0,
            static_cast<size_t>(transferBytes));
        auto* uploadBase = static_cast<BYTE*>(pendingUploadCpu_);
        for (size_t i = 0; i < image.mips.size(); ++i)
        {
            const level_texture::Mip& mip = image.mips[i];
            const UINT64 offset = footprints[i].Offset;
            const UINT rowPitch = footprints[i].Footprint.RowPitch;
            for (UINT y = 0; y < rows[i]; ++y)
            {
                std::memcpy(uploadBase + static_cast<size_t>(offset) +
                        static_cast<size_t>(y) * rowPitch,
                    mip.data + static_cast<size_t>(y) * mip.rowPitch,
                    static_cast<size_t>(rowBytes[i]));
            }
        }
        pendingUpload_->Unmap(0, nullptr);
        pendingUploadCpu_ = nullptr;

        hr = allocator_->Reset();
        if (FAILED(hr))
            return poison(hr);
        hr = list_->Reset(allocator_.Get(), nullptr);
        if (FAILED(hr))
            return poison(hr);

        for (size_t i = 0; i < image.mips.size(); ++i)
        {
            D3D12_TEXTURE_COPY_LOCATION dst{};
            dst.pResource = pendingTexture_.Get();
            dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            dst.SubresourceIndex = static_cast<UINT>(i);
            D3D12_TEXTURE_COPY_LOCATION src{};
            src.pResource = pendingUpload_.Get();
            src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            src.PlacedFootprint = footprints[i];
            list_->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        }

        Transition(list_.Get(), pendingTexture_.Get(),
            D3D12_RESOURCE_STATE_COPY_DEST,
            D3D12_RESOURCE_STATE_COPY_SOURCE);
        for (size_t i = 0; i < image.mips.size(); ++i)
        {
            D3D12_TEXTURE_COPY_LOCATION dst{};
            dst.pResource = pendingReadback_.Get();
            dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            dst.PlacedFootprint = footprints[i];
            D3D12_TEXTURE_COPY_LOCATION src{};
            src.pResource = pendingTexture_.Get();
            src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            src.SubresourceIndex = static_cast<UINT>(i);
            list_->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        }
        Transition(list_.Get(), pendingTexture_.Get(),
            D3D12_RESOURCE_STATE_COPY_SOURCE,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE |
                D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

        hr = list_->Close();
        if (FAILED(hr))
            return poison(hr);
        ID3D12CommandList* const lists[] = { list_.Get() };
        r5_audit::SubmitScope submit("texture_upload");
        queue->ExecuteCommandLists(1, lists);

        const UINT64 signalled = fenceNext;
        hr = queue->Signal(fence, signalled);
        if (FAILED(hr))
            return poison(hr);
        r5::noteSignal(signalled);
        ++fenceNext;
        hr = WaitForValue(fence, signalled, fenceEvent);
        if (FAILED(hr))
            return poison(hr);

        const D3D12_RANGE readbackRange{
            0, static_cast<SIZE_T>(transferBytes)
        };
        hr = pendingReadback_->Map(
            0, &readbackRange, &pendingReadbackCpu_);
        if (FAILED(hr))
            return poison(hr);

        constexpr UINT64 offset = 14695981039346656037ull;
        constexpr UINT64 prime = 1099511628211ull;
        UINT64 hash = offset;
        const auto* readbackBase =
            static_cast<const BYTE*>(pendingReadbackCpu_);
        for (size_t i = 0; i < image.mips.size(); ++i)
        {
            const level_texture::Mip& mip = image.mips[i];
            const UINT rowPitch = footprints[i].Footprint.RowPitch;
            for (UINT y = 0; y < rows[i]; ++y)
            {
                const auto* source =
                    mip.data + static_cast<size_t>(y) * mip.rowPitch;
                const auto* actual =
                    readbackBase + static_cast<size_t>(footprints[i].Offset) +
                    static_cast<size_t>(y) * rowPitch;
                if (std::memcmp(source, actual,
                        static_cast<size_t>(rowBytes[i])) != 0)
                {
                    const D3D12_RANGE noWrite{ 0, 0 };
                    pendingReadback_->Unmap(0, &noWrite);
                    pendingReadbackCpu_ = nullptr;
                    return poison(E_FAIL);
                }
                for (UINT x = 0; x < rowBytes[i]; ++x)
                {
                    hash ^= actual[x];
                    hash *= prime;
                }
            }
        }
        if (hash != sourceHash)
        {
            const D3D12_RANGE noWrite{ 0, 0 };
            pendingReadback_->Unmap(0, &noWrite);
            pendingReadbackCpu_ = nullptr;
            return poison(E_FAIL);
        }

        const D3D12_RANGE noWrite{ 0, 0 };
        pendingReadback_->Unmap(0, &noWrite);
        pendingReadbackCpu_ = nullptr;

        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = desc.Format;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping =
            D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MostDetailedMip = 0;
        srv.Texture2D.MipLevels = desc.MipLevels;
        D3D12_CPU_DESCRIPTOR_HANDLE cpu =
            srvHeap_->GetCPUDescriptorHandleForHeapStart();
        cpu.ptr += static_cast<SIZE_T>(image.id) * srvStride_;
        device->CreateShaderResourceView(
            pendingTexture_.Get(), &srv, cpu);

        Entry& entry = entries_[image.id];
        entry.resource = std::move(pendingTexture_);
        entry.desc = srv;
        entry.bytes = activeBytes;
        entry.hash = hash;
        pendingUpload_.Reset();
        pendingReadback_.Reset();
        ++uploaded_;
        verifiedHash = hash;
        return S_OK;
    }

    HRESULT end()
    {
        if (!initialized_ || !active_ || sealed_)
            return R5_UNEXPECTED;
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (uploaded_ != entries_.size())
            return poison(E_INVALIDARG);
        for (const Entry& entry : entries_)
        {
            if (!entry.resource)
                return poison(E_INVALIDARG);
        }
        sealed_ = true;
        return S_OK;
    }

    HRESULT lookup(UINT id, ID3D12Resource** borrowed,
        D3D12_SHADER_RESOURCE_VIEW_DESC* descriptor,
        D3D12_CPU_DESCRIPTOR_HANDLE* cpu,
        D3D12_GPU_DESCRIPTOR_HANDLE* gpu) const
    {
        if (borrowed == nullptr || descriptor == nullptr ||
            cpu == nullptr || gpu == nullptr)
        {
            return E_POINTER;
        }
        *borrowed = nullptr;
        *descriptor = {};
        *cpu = {};
        *gpu = {};
        if (!initialized_ || !active_ || !sealed_)
            return R5_UNEXPECTED;
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (id >= entries_.size() || !entries_[id].resource)
            return E_INVALIDARG;
        id = animations_.map(id);
        if (!entries_[id].resource)
            return E_INVALIDARG;
        *borrowed = entries_[id].resource.Get();
        *descriptor = entries_[id].desc;
        *cpu = srvHeap_->GetCPUDescriptorHandleForHeapStart();
        *gpu = srvHeap_->GetGPUDescriptorHandleForHeapStart();
        cpu->ptr += static_cast<SIZE_T>(id) * srvStride_;
        gpu->ptr += static_cast<UINT64>(id) * srvStride_;
        return S_OK;
    }

    HRESULT tables(ID3D12DescriptorHeap** srv,
        ID3D12DescriptorHeap** samplers) const
    {
        if (srv == nullptr || samplers == nullptr)
            return E_POINTER;
        *srv = nullptr;
        *samplers = nullptr;
        if (!initialized_ || !active_ || !sealed_)
            return R5_UNEXPECTED;
        if (FAILED(brokenHr_))
            return brokenHr_;
        *srv = srvHeap_.Get();
        *samplers = samplerHeap_.Get();
        return S_OK;
    }

    HRESULT sequence(const level_texture::Animation& animation)
    {
        if (!initialized_ || !active_ || sealed_)
            return R5_UNEXPECTED;
        return animations_.add(static_cast<std::uint32_t>(entries_.size()), animation) ? S_OK : E_INVALIDARG;
    }

    void time(std::uint32_t timeMs) { animations_.select(timeMs); }

    bool active() const { return active_; }
    UINT64 bytes() const
    {
        UINT64 total = 0;
        for (const Entry& entry : entries_)
            total += entry.bytes;
        return total;
    }

    // Telemetry accessors for r5_level_upload.h. Numeric results are UINT64.
    UINT64 textureCount() const
    {
        UINT64 count = 0;
        for (const Entry& entry : entries_)
            if (entry.resource)
                ++count;
        return count;
    }

    // SRV and sampler heap existence: 2 while loaded, 0 once released.
    UINT64 heapCount() const
    {
        UINT64 count = 0;
        if (srvHeap_)
            ++count;
        if (samplerHeap_)
            ++count;
        return count;
    }

    HRESULT unloadIdle()
    {
        if (!initialized_ || !active_)
            return S_FALSE;
        const HRESULT failure = brokenHr_;
        reset();
        return failure;
    }

    void reset() noexcept
    {
        if (pendingUploadCpu_ != nullptr && pendingUpload_)
        {
            pendingUpload_->Unmap(0, nullptr);
            pendingUploadCpu_ = nullptr;
        }
        if (pendingReadbackCpu_ != nullptr && pendingReadback_)
        {
            const D3D12_RANGE noWrite{ 0, 0 };
            pendingReadback_->Unmap(0, &noWrite);
            pendingReadbackCpu_ = nullptr;
        }
        pendingUpload_.Reset();
        pendingReadback_.Reset();
        pendingTexture_.Reset();
        list_.Reset();
        allocator_.Reset();
        samplerHeap_.Reset();
        srvHeap_.Reset();
        entries_.clear();
        animations_.clear();
        srvStride_ = 0;
        uploaded_ = 0;
        sampler_ = {};
        initialized_ = false;
        active_ = false;
        sealed_ = false;
        brokenHr_ = S_OK;
    }

private:
    struct Entry
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        D3D12_SHADER_RESOURCE_VIEW_DESC desc{};
        UINT64 bytes = 0;
        UINT64 hash = 0;
    };

    static DXGI_FORMAT ToDxgi(level_texture::Format format)
    {
        using Format = level_texture::Format;
        switch (format)
        {
        case Format::BC1: return DXGI_FORMAT_BC1_UNORM;
        case Format::BC1_SRGB: return DXGI_FORMAT_BC1_UNORM_SRGB;
        case Format::BC2: return DXGI_FORMAT_BC2_UNORM;
        case Format::BC2_SRGB: return DXGI_FORMAT_BC2_UNORM_SRGB;
        case Format::BC3: return DXGI_FORMAT_BC3_UNORM;
        case Format::BC3_SRGB: return DXGI_FORMAT_BC3_UNORM_SRGB;
        case Format::BC4: return DXGI_FORMAT_BC4_UNORM;
        case Format::BC4_SNORM: return DXGI_FORMAT_BC4_SNORM;
        case Format::BC5: return DXGI_FORMAT_BC5_UNORM;
        case Format::BC5_SNORM: return DXGI_FORMAT_BC5_SNORM;
        case Format::BC6H_UF16: return DXGI_FORMAT_BC6H_UF16;
        case Format::BC6H_SF16: return DXGI_FORMAT_BC6H_SF16;
        case Format::BC7: return DXGI_FORMAT_BC7_UNORM;
        case Format::BC7_SRGB: return DXGI_FORMAT_BC7_UNORM_SRGB;
        case Format::RGBA8: return DXGI_FORMAT_R8G8B8A8_UNORM;
        case Format::RGBA8_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        case Format::BGRA8: return DXGI_FORMAT_B8G8R8A8_UNORM;
        case Format::BGRA8_SRGB: return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        case Format::BGRX8: return DXGI_FORMAT_B8G8R8X8_UNORM;
        case Format::BGRX8_SRGB: return DXGI_FORMAT_B8G8R8X8_UNORM_SRGB;
        case Format::R8: return DXGI_FORMAT_R8_UNORM;
        case Format::RG8: return DXGI_FORMAT_R8G8_UNORM;
        case Format::A8: return DXGI_FORMAT_A8_UNORM;
        case Format::RGBA16F: return DXGI_FORMAT_R16G16B16A16_FLOAT;
        case Format::Invalid: break;
        }
        return DXGI_FORMAT_UNKNOWN;
    }

    static bool IsCompressed(level_texture::Format format)
    {
        using Format = level_texture::Format;
        return format == Format::BC1 || format == Format::BC1_SRGB ||
            format == Format::BC2 || format == Format::BC2_SRGB ||
            format == Format::BC3 || format == Format::BC3_SRGB ||
            format == Format::BC4 || format == Format::BC4_SNORM ||
            format == Format::BC5 || format == Format::BC5_SNORM ||
            format == Format::BC6H_UF16 ||
            format == Format::BC6H_SF16 ||
            format == Format::BC7 || format == Format::BC7_SRGB;
    }

    static HRESULT CreateTransfer(
        ID3D12Device* device, D3D12_HEAP_TYPE heapType,
        UINT64 bytes, D3D12_RESOURCE_STATES state,
        ID3D12Resource** out)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = heapType;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = bytes;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_UNKNOWN;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return device->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
            IID_PPV_ARGS(out));
    }

    static void Transition(ID3D12GraphicsCommandList* list,
        ID3D12Resource* resource, D3D12_RESOURCE_STATES before,
        D3D12_RESOURCE_STATES after)
    {
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = resource;
        barrier.Transition.StateBefore = before;
        barrier.Transition.StateAfter = after;
        barrier.Transition.Subresource =
            D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        list->ResourceBarrier(1, &barrier);
    }

    HRESULT poison(HRESULT hr)
    {
        if (SUCCEEDED(brokenHr_) && FAILED(hr))
            brokenHr_ = hr;
        return hr;
    }

    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator_;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> samplerHeap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> pendingUpload_;
    Microsoft::WRL::ComPtr<ID3D12Resource> pendingReadback_;
    Microsoft::WRL::ComPtr<ID3D12Resource> pendingTexture_;
    void* pendingUploadCpu_ = nullptr;
    void* pendingReadbackCpu_ = nullptr;
    std::vector<Entry> entries_;
    level_texture::Animations animations_;
    level_texture::Sampler sampler_{};
    UINT srvStride_ = 0;
    size_t uploaded_ = 0;
    HRESULT brokenHr_ = S_OK;
    bool initialized_ = false;
    bool active_ = false;
    bool sealed_ = false;
};

HRESULT textureLookup(UINT32 id, ID3D12Resource** borrowed,
    D3D12_SHADER_RESOURCE_VIEW_DESC* descriptor,
    D3D12_CPU_DESCRIPTOR_HANDLE* cpu,
    D3D12_GPU_DESCRIPTOR_HANDLE* gpu);
HRESULT textureTables(ID3D12DescriptorHeap** srv,
    ID3D12DescriptorHeap** samplers);

} // namespace r5::native
