#pragma once

// r5_native_arena.h — per-frame upload arena and descriptor tables ("r5 native").
//
// Standalone header-only unit. No PCH, no engine
// includes — only the Windows SDK, WRL and the C++ standard library.
// C++20, NOMINMAX, namespace r5::native. Single render thread; no GPU
// work is performed here and no exceptions escape.
//
// Frame protocol: init() once, then per frame begin() only after the
// slot's fence wait has verified the GPU is done, any number of
// upload()/constants()/table() calls, then seal() with the actual
// submission fence. One persistently mapped UPLOAD buffer and one
// shader-visible CBV_SRV_UAV descriptor heap are kept; the cursors
// rewind on begin() and never wrap within a frame.
//
// Failure model: exact-fit allocations succeed; exhaustion (including
// any nonzero table count beyond the remaining range) reports
// E_OUTOFMEMORY; invalid arguments report E_INVALIDARG; wrong-state
// use reports E_UNEXPECTED; begin() while the sealed fence is still
// unretired reports DXGI_ERROR_WAS_STILL_DRAWING and begin(UINT64_MAX)
// reports DXGI_ERROR_DEVICE_REMOVED; seal() rejects 0, UINT64_MAX, or
// any fence not strictly above both the completed value kept at
// begin() and the previous seal. Failed calls never advance the
// cursors and never write the out parameter. init() rejects re-init
// while live. Device removal surfaces as the failing init() HRESULT
// and the caller must reset() the arena afterwards.
//
// The object itself carries no onboard storage (only handles plus a
// few scalars), so a ring may hold FrameArena instances directly.
// Moved-from arenas are empty and harmless to destroy.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

#include "r5_native_fail.h"
#include "../../Include/level_arena_share.h"

namespace r5::native
{
// CPU-visible slice of the frame's persistent upload buffer. The
// resource pointer is borrowed (no AddRef); the arena owns it.
struct UploadSlice
{
    ID3D12Resource* resource;
    BYTE* cpu;
    D3D12_GPU_VIRTUAL_ADDRESS gpu;
    UINT64 offset;
    UINT64 size;
};

// Contiguous run of shader-visible CBV_SRV_UAV descriptors carved from
// the frame's heap. The heap pointer is borrowed (no AddRef).
struct Table
{
    ID3D12DescriptorHeap* heap;
    D3D12_CPU_DESCRIPTOR_HANDLE cpu;
    D3D12_GPU_DESCRIPTOR_HANDLE gpu;
    UINT stride;
    UINT count;
};

class FrameArena
{
public:
    FrameArena() = default;
    ~FrameArena() { reset(); }

    FrameArena(const FrameArena&) = delete;
    FrameArena& operator=(const FrameArena&) = delete;

    FrameArena(FrameArena&& other) noexcept
        : upload_(std::move(other.upload_))
        , heap_(std::move(other.heap_))
        , cpu_(other.cpu_)
        , gpuBase_(other.gpuBase_)
        , capacity_(other.capacity_)
        , cursor_(other.cursor_)
        , descriptorTotal_(other.descriptorTotal_)
        , descriptorUsed_(other.descriptorUsed_)
        , stride_(other.stride_)
        , sealedFence_(other.sealedFence_)
        , completedAtBegin_(other.completedAtBegin_)
        , initialized_(other.initialized_)
        , open_(other.open_)
        , hasSealed_(other.hasSealed_)
        , shared_(std::move(other.shared_))
        , device_(std::move(other.device_))
        , pages_(std::move(other.pages_))
        , page_(other.page_)
        , filled_(other.filled_)
    {
        other.cpu_ = nullptr;
        other.gpuBase_ = 0;
        other.capacity_ = 0;
        other.cursor_ = 0;
        other.descriptorTotal_ = 0;
        other.descriptorUsed_ = 0;
        other.stride_ = 0;
        other.sealedFence_ = 0;
        other.completedAtBegin_ = 0;
        other.initialized_ = false;
        other.open_ = false;
        other.hasSealed_ = false;
    }

    FrameArena& operator=(FrameArena&& other) noexcept
    {
        if (this != &other)
        {
            reset();
            upload_ = std::move(other.upload_);
            heap_ = std::move(other.heap_);
            cpu_ = other.cpu_;
            gpuBase_ = other.gpuBase_;
            capacity_ = other.capacity_;
            cursor_ = other.cursor_;
            descriptorTotal_ = other.descriptorTotal_;
            descriptorUsed_ = other.descriptorUsed_;
            stride_ = other.stride_;
            sealedFence_ = other.sealedFence_;
            completedAtBegin_ = other.completedAtBegin_;
            initialized_ = other.initialized_;
            open_ = other.open_;
            hasSealed_ = other.hasSealed_;
            shared_ = std::move(other.shared_);
            device_ = std::move(other.device_);
            pages_ = std::move(other.pages_);
            page_ = other.page_;
            filled_ = other.filled_;
            other.cpu_ = nullptr;
            other.gpuBase_ = 0;
            other.capacity_ = 0;
            other.cursor_ = 0;
            other.descriptorTotal_ = 0;
            other.descriptorUsed_ = 0;
            other.stride_ = 0;
            other.sealedFence_ = 0;
            other.completedAtBegin_ = 0;
            other.initialized_ = false;
            other.open_ = false;
            other.hasSealed_ = false;
        }
        return *this;
    }

    // Creates the persistent UPLOAD buffer of `uploadBytes` and the
    // shader-visible heap of `descriptorCount` descriptors. Closed
    // afterwards: call begin() before allocating. Rejects re-init while
    // live; reset() first after the GPU is idle.
    HRESULT init(ID3D12Device* device, UINT64 uploadBytes, UINT descriptorCount)
    {
        if (initialized_)
            return R5_UNEXPECTED;
        if (device == nullptr || uploadBytes == 0 || descriptorCount == 0)
            return E_INVALIDARG;

        D3D12_HEAP_PROPERTIES heapProps{};
        heapProps.Type = D3D12_HEAP_TYPE_UPLOAD;
        heapProps.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
        heapProps.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;

        D3D12_RESOURCE_DESC bufferDesc{};
        bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        bufferDesc.Width = uploadBytes;
        bufferDesc.Height = 1;
        bufferDesc.DepthOrArraySize = 1;
        bufferDesc.MipLevels = 1;
        bufferDesc.Format = DXGI_FORMAT_UNKNOWN;
        bufferDesc.SampleDesc.Count = 1;
        bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        HRESULT hr = device->CreateCommittedResource(&heapProps, D3D12_HEAP_FLAG_NONE, &bufferDesc,
            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload_));
        if (FAILED(hr))
            return hr; // Includes device-removed failures; nothing to undo yet.

        void* mapped = nullptr;
        const D3D12_RANGE emptyRead{ 0, 0 };
        hr = upload_->Map(0, &emptyRead, &mapped);
        if (FAILED(hr))
        {
            upload_.Reset();
            return hr;
        }

        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heapDesc.NumDescriptors = descriptorCount;
        heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;

        hr = device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&heap_));
        if (FAILED(hr))
        {
            upload_->Unmap(0, nullptr);
            upload_.Reset();
            return hr;
        }

        cpu_ = static_cast<BYTE*>(mapped);
        gpuBase_ = upload_->GetGPUVirtualAddress();
        capacity_ = uploadBytes;
        cursor_ = 0;
        descriptorTotal_ = descriptorCount;
        descriptorUsed_ = 0;
        stride_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        device_ = device;
        initialized_ = true;
        return S_OK;
    }

    // Closed -> open. `completed` is the verified retired fence value;
    // UINT64_MAX reports DXGI_ERROR_DEVICE_REMOVED. Reports
    // DXGI_ERROR_WAS_STILL_DRAWING while the sealed fence is still
    // unretired. Double begin reports E_UNEXPECTED.
    HRESULT begin(UINT64 completed)
    {
        if (!initialized_)
            return R5_UNEXPECTED;
        if (completed == UINT64_MAX)
            return DXGI_ERROR_DEVICE_REMOVED;
        if (open_)
            return R5_UNEXPECTED;
        if (hasSealed_ && completed < sealedFence_)
            return DXGI_ERROR_WAS_STILL_DRAWING;
        cursor_ = 0;
        page_ = 0;
        filled_ = 0;
        shared_.clear();
        descriptorUsed_ = 0;
        completedAtBegin_ = completed;
        open_ = true;
        return S_OK;
    }

    // Reserves `size` bytes at `alignment` (must be a power of two).
    // Exact fit succeeds. A full page opens the next one (kept for later
    // frames), so a heavy frame grows the arena; only past kMaxPages, or
    // when the device refuses the memory, is it E_OUTOFMEMORY.
    HRESULT upload(UINT64 size, UINT64 alignment, UploadSlice& out)
    {
        if (!initialized_ || !open_)
            return R5_UNEXPECTED;
        if (size == 0 || !IsPow2(alignment))
            return E_INVALIDARG;
        const UINT64 mask = alignment - 1;
        if (cursor_ > UINT64_MAX - mask)
            return E_INVALIDARG;
        UINT64 aligned = (cursor_ + mask) & ~mask;
        const UINT64 pageCapacity = page_ ? pages_[page_ - 1].size : capacity_;
        if (aligned > pageCapacity || size > pageCapacity - aligned)
        {
            const HRESULT hr = nextPage(size);
            if (FAILED(hr))
                return hr;
            aligned = 0;
        }
        out.resource = page_ ? pages_[page_ - 1].resource.Get() : upload_.Get();
        out.cpu = (page_ ? pages_[page_ - 1].cpu : cpu_) + static_cast<size_t>(aligned);
        out.gpu = (page_ ? pages_[page_ - 1].gpu : gpuBase_) + aligned;
        out.offset = aligned;
        out.size = size;
        cursor_ = aligned + size;
        return S_OK;
    }

    // Pages this arena holds, the first included.
    size_t pageCount() const { return initialized_ ? pages_.size() + 1 : 0; }

    // Copies up to 64 KiB into a 256-aligned, zero-padded slice.
    HRESULT constants(const void* data, UINT bytes, UploadSlice& out)
    {
        if (!initialized_ || !open_)
            return R5_UNEXPECTED;
        if (data == nullptr || bytes == 0 || bytes > 65536)
            return E_INVALIDARG;
        const UINT64 padded = (static_cast<UINT64>(bytes) + 255) & ~static_cast<UINT64>(255);
        UploadSlice slice{};
        const HRESULT hr = upload(padded, 256, slice);
        if (FAILED(hr))
            return hr;
        memcpy(slice.cpu, data, bytes);
        if (padded > bytes)
            memset(slice.cpu + bytes, 0, static_cast<size_t>(padded - bytes));
        out = slice;
        return S_OK;
    }

    // constants() that reuses this frame's slice of an identical block. For
    // large blocks repeated across draws and passes (bone palettes).
    HRESULT constantsShared(const void* data, UINT bytes, UploadSlice& out)
    {
        if (!initialized_ || !open_)
            return R5_UNEXPECTED;
        if (data == nullptr || bytes == 0)
            return E_INVALIDARG;
        if (const UploadSlice* found = shared_.find(data, bytes))
        {
            out = *found;
            return S_OK;
        }
        const HRESULT hr = constants(data, bytes, out);
        if (SUCCEEDED(hr))
            shared_.add(data, bytes, out);
        return hr;
    }

    // Carves `count` shader-visible CBV_SRV_UAV descriptors. Any
    // nonzero count beyond the remaining range is E_OUTOFMEMORY.
    HRESULT table(UINT count, Table& out)
    {
        if (!initialized_ || !open_)
            return R5_UNEXPECTED;
        if (count == 0)
            return E_INVALIDARG;
        if (count > descriptorTotal_ - descriptorUsed_)
            return E_OUTOFMEMORY;
        const D3D12_CPU_DESCRIPTOR_HANDLE cpuBase = heap_->GetCPUDescriptorHandleForHeapStart();
        const D3D12_GPU_DESCRIPTOR_HANDLE gpuBase = heap_->GetGPUDescriptorHandleForHeapStart();
        const SIZE_T skip = static_cast<SIZE_T>(descriptorUsed_) * stride_;
        out.heap = heap_.Get();
        out.cpu.ptr = cpuBase.ptr + skip;
        out.gpu.ptr = gpuBase.ptr + skip;
        out.stride = stride_;
        out.count = count;
        descriptorUsed_ += count;
        return S_OK;
    }

    // Open -> closed. `fence` must be positive, not the UINT64_MAX
    // sentinel, and strictly greater than both the completed value kept
    // at begin() and the previous seal.
    HRESULT seal(UINT64 fence)
    {
        if (!initialized_ || !open_)
            return R5_UNEXPECTED;
        if (fence == 0 || fence == UINT64_MAX)
            return E_INVALIDARG;
        if (fence <= completedAtBegin_)
            return E_INVALIDARG;
        if (hasSealed_ && fence <= sealedFence_)
            return E_INVALIDARG;
        sealedFence_ = fence;
        hasSealed_ = true;
        open_ = false;
        return S_OK;
    }

    // Telemetry accessors: current allocation cursors. Both rewind to zero
    // on begin() and read zero on an uninitialized or reset arena.
    UINT64 usedBytes() const { return filled_ + cursor_; }
    UINT64 usedDescriptors() const { return descriptorUsed_; }

    // Full teardown (valid after idle only); safe on an empty arena.
    void reset() noexcept
    {
        if (upload_ && cpu_ != nullptr)
            upload_->Unmap(0, nullptr);
        cpu_ = nullptr;
        upload_.Reset();
        pages_.clear(); // a released resource unmaps itself
        device_.Reset();
        page_ = 0;
        filled_ = 0;
        heap_.Reset();
        gpuBase_ = 0;
        capacity_ = 0;
        cursor_ = 0;
        descriptorTotal_ = 0;
        descriptorUsed_ = 0;
        stride_ = 0;
        sealedFence_ = 0;
        completedAtBegin_ = 0;
        initialized_ = false;
        open_ = false;
        hasSealed_ = false;
    }

private:
    static bool IsPow2(UINT64 value) { return value != 0 && (value & (value - 1)) == 0; }

    static constexpr size_t kMaxPages = 16;

    struct Page
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        BYTE* cpu = nullptr;
        D3D12_GPU_VIRTUAL_ADDRESS gpu = 0;
        UINT64 size = 0;
    };

    // Moves to the next page able to hold `size`, creating it if needed.
    HRESULT nextPage(UINT64 size)
    {
        const UINT64 used = cursor_;
        size_t next = page_;
        while (next < pages_.size() && pages_[next].size < size)
            ++next;
        if (next == pages_.size())
        {
            if (pages_.size() + 1 >= kMaxPages)
                return E_OUTOFMEMORY;
            Page page;
            page.size = size > capacity_ ? size : capacity_;
            D3D12_HEAP_PROPERTIES heapProps{};
            heapProps.Type = D3D12_HEAP_TYPE_UPLOAD;
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Width = page.size;
            desc.Height = 1;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.SampleDesc.Count = 1;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            HRESULT hr = device_->CreateCommittedResource(&heapProps, D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&page.resource));
            if (FAILED(hr))
                return hr;
            void* mapped = nullptr;
            const D3D12_RANGE emptyRead{ 0, 0 };
            hr = page.resource->Map(0, &emptyRead, &mapped);
            if (FAILED(hr))
                return hr;
            page.cpu = static_cast<BYTE*>(mapped);
            page.gpu = page.resource->GetGPUVirtualAddress();
            pages_.push_back(std::move(page));
        }
        filled_ += used;
        cursor_ = 0;
        page_ = next + 1;
        return S_OK;
    }

    Microsoft::WRL::ComPtr<ID3D12Resource> upload_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> heap_;
    BYTE* cpu_ = nullptr;
    D3D12_GPU_VIRTUAL_ADDRESS gpuBase_ = 0;
    UINT64 capacity_ = 0;
    UINT64 cursor_ = 0;
    UINT descriptorTotal_ = 0;
    UINT descriptorUsed_ = 0;
    UINT stride_ = 0;
    UINT64 sealedFence_ = 0;
    UINT64 completedAtBegin_ = 0;
    bool initialized_ = false;
    bool open_ = false;
    bool hasSealed_ = false;
    level_arena_share::Index<UploadSlice> shared_;
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    std::vector<Page> pages_; // overflow pages after upload_
    size_t page_ = 0;         // 0 = upload_, else pages_[page_ - 1]
    UINT64 filled_ = 0;       // bytes used in the pages before page_
};

} // namespace r5::native
