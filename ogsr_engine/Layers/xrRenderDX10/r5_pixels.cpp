// r5 pixel capture (standalone Windows SDK, no PCH, C++20).
//
// Contract with the caller:
//   - pixels11() stages swapchain back buffer 0 BEFORE Present, maps the
//     staging copy, and writes a tight raw RGBA8 UNORM file with
//     CREATE_NEW disposition (fails when the file already exists).
//   - pixels12() records, on the caller's already-open DIRECT list, a copy
//     of `output` (which arrives in RENDER_TARGET) through COPY_SOURCE and
//     back to RENDER_TARGET, and stores a single readback buffer plus its
//     placed footprint. It never submits, never waits, and never holds
//     `output` beyond the recorded calls.
//   - savePixels12() is called ONLY after the caller has waited for fence
//     retirement of the list that ran pixels12(). It maps the stored
//     readback and writes the EXACT same raw RGBA8 layout as pixels11(),
//     then resets the stored state (the capture is single-shot).
//   - Raw file layout (both writers): Height rows of Width * 4 bytes,
//     R8 G8 B8 A8 order, no header, no padding. Row pitch padding in the
//     mapped source is skipped, never written.
//   - Accepted source shape: single-sampled 2D texture, exactly one
//     subresource (ArraySize/Depth == 1, MipLevels == 1), format
//     DXGI_FORMAT_R8G8B8A8_UNORM. Multisample, arrays, mips and any other
//     format are rejected. Null pointers and empty paths are rejected.
//   - Fail closed: every HRESULT is checked, exceptions are caught and
//     reported as E_FAIL, and a failed save consumes (resets) the pending
//     capture so stale pixels can never be written later.
//   - Single-threaded use only; deliberately no locking on this path.
//
// Build notes: this translation unit is standalone. It uses only the
// Windows SDK (windows.h, d3d11.h, d3d12.h, dxgi.h, WRL) plus C++ standard
// headers -- no engine headers and no precompiled header. Link d3d11.lib
// and d3d12.lib (pragma comments below do that for MSVC consumers).

#include <windows.h>

#include <d3d11.h>
#include <d3d12.h>
#include <dxgi.h>

#include <wrl/client.h>

#include <cstdint>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3d12.lib")

namespace r5
{
namespace
{

using Microsoft::WRL::ComPtr;

constexpr DXGI_FORMAT kPixelFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr UINT kBytesPerPixel = 4;

// Single pending D3D12 capture. Written by pixels12(), consumed by
// savePixels12(). Reset on every consume so a capture is single-shot.
ComPtr<ID3D12Resource> g_readback;
D3D12_PLACED_SUBRESOURCE_FOOTPRINT g_footprint{};
UINT g_width = 0;
UINT g_height = 0;
bool g_pending = false;

void ResetPixels12() noexcept
{
    g_readback.Reset();
    g_footprint = {};
    g_width = 0;
    g_height = 0;
    g_pending = false;
}

// Writes Height rows of Width * 4 bytes (tight, no padding) from a mapped
// source with the given source row pitch. CREATE_NEW: fails if the file
// already exists. Returns S_OK or the failing HRESULT.
HRESULT WriteRawRGBA8(const wchar_t* path, const void* bits, UINT64 srcRowPitch, UINT width, UINT height) noexcept
{
    if (path == nullptr || path[0] == L'\0')
        return E_INVALIDARG;
    if (bits == nullptr || width == 0 || height == 0)
        return E_INVALIDARG;

    const UINT64 rowBytes = static_cast<UINT64>(width) * kBytesPerPixel;
    if (srcRowPitch < rowBytes)
        return E_INVALIDARG;

    HANDLE file = ::CreateFileW(
        path, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return HRESULT_FROM_WIN32(::GetLastError());

    HRESULT hr = S_OK;
    const auto* src = static_cast<const std::uint8_t*>(bits);
    for (UINT y = 0; y < height; ++y)
    {
        DWORD written = 0;
        if (!::WriteFile(file, src + static_cast<UINT64>(y) * srcRowPitch,
                static_cast<DWORD>(rowBytes), &written, nullptr) ||
            written != rowBytes)
        {
            hr = HRESULT_FROM_WIN32(::GetLastError());
            if (SUCCEEDED(hr))
                hr = E_FAIL;
            break;
        }
    }

    ::CloseHandle(file);
    if (FAILED(hr))
        ::DeleteFileW(path);
    return hr;
}

} // namespace

// Stages swapchain back buffer 0 BEFORE Present, maps the staging copy and
// writes a tight raw RGBA8 UNORM file (CREATE_NEW). The caller must call
// this before Present; no present happens here.
HRESULT pixels11(ID3D11Device* device, ID3D11DeviceContext* context, IDXGISwapChain* chain, const wchar_t* path)
{
    try
    {
        if (device == nullptr || context == nullptr || chain == nullptr)
            return E_INVALIDARG;
        if (path == nullptr || path[0] == L'\0')
            return E_INVALIDARG;

        ComPtr<ID3D11Texture2D> backbuffer;
        HRESULT hr = chain->GetBuffer(0, IID_PPV_ARGS(&backbuffer));
        if (FAILED(hr) || !backbuffer)
            return FAILED(hr) ? hr : E_FAIL;

        D3D11_TEXTURE2D_DESC srcDesc{};
        backbuffer->GetDesc(&srcDesc);
        if (srcDesc.Width == 0 || srcDesc.Height == 0)
            return E_INVALIDARG;
        if (srcDesc.Format != kPixelFormat)
            return E_INVALIDARG;
        if (srcDesc.SampleDesc.Count != 1 || srcDesc.SampleDesc.Quality != 0)
            return E_INVALIDARG; // reject multisample
        if (srcDesc.ArraySize != 1 || srcDesc.MipLevels != 1)
            return E_INVALIDARG; // reject arrays / mips

        D3D11_TEXTURE2D_DESC stageDesc{};
        stageDesc.Width = srcDesc.Width;
        stageDesc.Height = srcDesc.Height;
        stageDesc.MipLevels = 1;
        stageDesc.ArraySize = 1;
        stageDesc.Format = kPixelFormat;
        stageDesc.SampleDesc.Count = 1;
        stageDesc.SampleDesc.Quality = 0;
        stageDesc.Usage = D3D11_USAGE_STAGING;
        stageDesc.BindFlags = 0;
        stageDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        stageDesc.MiscFlags = 0;

        ComPtr<ID3D11Texture2D> staging;
        hr = device->CreateTexture2D(&stageDesc, nullptr, &staging);
        if (FAILED(hr) || !staging)
            return FAILED(hr) ? hr : E_FAIL;

        context->CopyResource(staging.Get(), backbuffer.Get());

        D3D11_MAPPED_SUBRESOURCE mapped{};
        hr = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
        if (FAILED(hr))
            return hr;
        if (mapped.pData == nullptr)
        {
            context->Unmap(staging.Get(), 0);
            return E_FAIL;
        }

        hr = WriteRawRGBA8(path, mapped.pData, mapped.RowPitch, srcDesc.Width, srcDesc.Height);
        context->Unmap(staging.Get(), 0);
        return hr;
    }
    catch (...)
    {
        return E_FAIL;
    }
}

// Records, on the caller's open DIRECT list, transitions + copy of the
// current RENDER_TARGET output through COPY_SOURCE and back to
// RENDER_TARGET, and stores a single readback buffer + footprint for a
// later savePixels12() after fence retirement.
HRESULT pixels12(ID3D12Device* device, ID3D12GraphicsCommandList* list, ID3D12Resource* output)
{
    try
    {
        if (device == nullptr || list == nullptr || output == nullptr)
            return E_INVALIDARG;

        const D3D12_RESOURCE_DESC outDesc = output->GetDesc();
        if (outDesc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D)
            return E_INVALIDARG;
        if (outDesc.Width == 0 || outDesc.Height == 0)
            return E_INVALIDARG;
        if (outDesc.Format != kPixelFormat)
            return E_INVALIDARG;
        if (outDesc.SampleDesc.Count != 1 || outDesc.SampleDesc.Quality != 0)
            return E_INVALIDARG; // reject multisample
        if (outDesc.DepthOrArraySize != 1 || outDesc.MipLevels != 1)
            return E_INVALIDARG; // reject arrays (incl. cubemaps) / mips
        if (outDesc.Height > 0xFFFFu || outDesc.Width > 0xFFFFFFFFull)
            return E_INVALIDARG;

        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
        UINT64 totalBytes = 0;
        device->GetCopyableFootprints(&outDesc, 0, 1, 0, &footprint, nullptr, nullptr, &totalBytes);
        if (totalBytes == 0 || footprint.Footprint.Width == 0 || footprint.Footprint.Height == 0)
            return E_FAIL;

        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        heap.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
        heap.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;

        D3D12_RESOURCE_DESC bufDesc{};
        bufDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bufDesc.Width = totalBytes;
        bufDesc.Height = 1;
        bufDesc.DepthOrArraySize = 1;
        bufDesc.MipLevels = 1;
        bufDesc.Format = DXGI_FORMAT_UNKNOWN;
        bufDesc.SampleDesc.Count = 1;
        bufDesc.SampleDesc.Quality = 0;
        bufDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        bufDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

        ComPtr<ID3D12Resource> readback;
        HRESULT hr = device->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &bufDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback));
        if (FAILED(hr) || !readback)
            return FAILED(hr) ? hr : E_FAIL;

        D3D12_RESOURCE_BARRIER toCopy{};
        toCopy.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        toCopy.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
        toCopy.Transition.pResource = output;
        toCopy.Transition.Subresource = 0;
        toCopy.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        toCopy.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
        list->ResourceBarrier(1, &toCopy);

        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = readback.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint = footprint;

        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = output;
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        src.SubresourceIndex = 0;

        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

        D3D12_RESOURCE_BARRIER toRT{};
        toRT.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        toRT.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
        toRT.Transition.pResource = output;
        toRT.Transition.Subresource = 0;
        toRT.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
        toRT.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        list->ResourceBarrier(1, &toRT);

        g_readback = readback;
        g_footprint = footprint;
        g_width = static_cast<UINT>(outDesc.Width);
        g_height = outDesc.Height;
        g_pending = true;
        return S_OK;
    }
    catch (...)
    {
        ResetPixels12();
        return E_FAIL;
    }
}

// Maps the stored readback (valid only after the caller waited for fence
// retirement of the pixels12() list) and writes the exact same raw RGBA8
// layout as pixels11() with CREATE_NEW, then resets the stored state. The
// pending capture is consumed even on failure (fail closed, no stale data).
HRESULT savePixels12(const wchar_t* path)
{
    try
    {
        if (path == nullptr || path[0] == L'\0')
            return E_INVALIDARG;
        if (!g_pending || !g_readback)
            return HRESULT_FROM_WIN32(ERROR_INVALID_STATE);

        // Consume first so every exit path resets the single-shot state.
        ComPtr<ID3D12Resource> readback = g_readback;
        const D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = g_footprint;
        const UINT width = g_width;
        const UINT height = g_height;
        ResetPixels12();

        if (!readback || width == 0 || height == 0)
            return E_FAIL;

        void* bits = nullptr;
        HRESULT hr = readback->Map(0, nullptr, &bits);
        if (FAILED(hr))
            return hr;
        if (bits == nullptr)
        {
            readback->Unmap(0, nullptr);
            return E_FAIL;
        }

        hr = WriteRawRGBA8(path, bits, footprint.Footprint.RowPitch, width, height);
        readback->Unmap(0, nullptr);
        return hr;
    }
    catch (...)
    {
        ResetPixels12();
        return E_FAIL;
    }
}

} // namespace r5
