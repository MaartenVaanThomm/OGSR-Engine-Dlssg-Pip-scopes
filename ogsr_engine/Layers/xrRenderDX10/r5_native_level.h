#pragma once

// r5_native_level.h - native level geometry upload backend ("r5").
//
// Standalone header-only unit. Windows SDK, WRL and C++ standard headers
// only. The game-facing declarations live in r5_level_upload.h and contain
// no SDK types.
//
// Each buffer is uploaded through one dedicated arena into a persistent
// default-heap resource owned by one dedicated registry. The same command
// list copies the result into readback memory. The shared DIRECT queue and
// monotonic fence are borrowed from r5_device.cpp. A bounded wait verifies
// every source byte before levelBuffer returns.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "../../Include/r5_audit.h"
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "r5_native_arena.h"
#include "r5_native_frames.h"
#include "r5_native_resources.h"

#include "r5_native_fail.h"

namespace r5::native
{

class LevelUpload
{
public:
    static constexpr UINT kRegistryCapacity = 256;
    static constexpr UINT64 kArenaBytes = 4ull * 1024ull * 1024ull;
    static constexpr UINT64 kMaxBufferBytes = kArenaBytes;

    LevelUpload() = default;
    LevelUpload(const LevelUpload&) = delete;
    LevelUpload& operator=(const LevelUpload&) = delete;

    HRESULT begin(ID3D12Device* device)
    {
        if (device == nullptr)
            return E_POINTER;
        if (initialized_)
            return R5_UNEXPECTED;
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
        hr = arena_.init(device, kArenaBytes, 1);
        if (FAILED(hr))
        {
            reset();
            return hr;
        }
        hr = resources_.init(device, kRegistryCapacity);
        if (FAILED(hr))
        {
            reset();
            return hr;
        }
        try
        {
            entries_.reserve(kRegistryCapacity);
        }
        catch (...)
        {
            reset();
            return E_OUTOFMEMORY;
        }
        initialized_ = true;
        active_ = true;
        sealed_ = false;
        return S_OK;
    }

    HRESULT buffer(ID3D12Device* device, ID3D12CommandQueue* queue, ID3D12Fence* fence,
        HANDLE fenceEvent, UINT64& fenceNext, bool alternate, bool indices, UINT32 id,
        const void* src, UINT32 bytes, UINT64& verifiedHash)
    {
        if (device == nullptr || queue == nullptr || fence == nullptr || fenceEvent == nullptr)
            return E_POINTER;
        if (src == nullptr || bytes == 0 || bytes > kMaxBufferBytes)
            return E_INVALIDARG;
        if (!initialized_ || !active_ || sealed_)
            return R5_UNEXPECTED;
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (entries_.size() >= kRegistryCapacity)
            return E_OUTOFMEMORY;
        if (find(alternate, indices, id) != nullptr)
            return E_INVALIDARG;
        if (fenceNext == 0 || fenceNext == UINT64_MAX)
            return E_INVALIDARG;

        const UINT64 completed = fence->GetCompletedValue();
        HRESULT hr = arena_.begin(completed);
        if (FAILED(hr))
            return poison(hr);
        hr = allocator_->Reset();
        if (FAILED(hr))
            return poison(hr);
        hr = list_->Reset(allocator_.Get(), nullptr);
        if (FAILED(hr))
            return poison(hr);

        hr = createReadback(device, bytes);
        if (FAILED(hr))
            return abandonList(hr);
        const D3D12_RANGE read{ 0, static_cast<SIZE_T>(bytes) };
        void* mapped = nullptr;
        hr = pendingReadback_->Map(0, &read, &mapped);
        if (FAILED(hr))
            return abandonList(hr);
        pendingCpu_ = mapped;
        pendingBytes_ = bytes;

        Handle handle{};
        hr = resources_.buffer(list_.Get(), arena_, src, bytes,
            D3D12_RESOURCE_STATE_COPY_DEST, handle);
        if (FAILED(hr))
            return abandonList(hr);

        hr = resources_.transition(list_.Get(), handle,
            D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
        if (FAILED(hr))
            return abandonList(hr);

        ID3D12Resource* geometry = nullptr;
        hr = resources_.get(handle, &geometry);
        if (FAILED(hr))
            return abandonList(hr);
        list_->CopyBufferRegion(pendingReadback_.Get(), 0, geometry, 0, bytes);

        const D3D12_RESOURCE_STATES drawState = indices
            ? D3D12_RESOURCE_STATE_INDEX_BUFFER
            : D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
        hr = resources_.transition(list_.Get(), handle,
            D3D12_RESOURCE_STATE_COPY_SOURCE, drawState);
        if (FAILED(hr))
            return abandonList(hr);

        hr = list_->Close();
        if (FAILED(hr))
            return poison(hr);
        ID3D12CommandList* const lists[] = { list_.Get() };
        r5_audit::SubmitScope submit("level_upload");
        queue->ExecuteCommandLists(1, lists);
        resources_.submitted();

        const UINT64 signalled = fenceNext;
        hr = queue->Signal(fence, signalled);
        if (FAILED(hr))
            return poison(hr);
        r5::noteSignal(signalled);
        ++fenceNext;
        hr = arena_.seal(signalled);
        if (FAILED(hr))
            return poison(hr);
        hr = WaitForValue(fence, signalled, fenceEvent);
        if (FAILED(hr))
            return poison(hr);

        if (std::memcmp(pendingCpu_, src, bytes) != 0)
            return poison(E_FAIL);
        const UINT64 hash = fnv1a64(pendingCpu_, bytes);
        releasePending();

        try
        {
            entries_.push_back({ alternate, indices, id, handle, bytes });
        }
        catch (...)
        {
            return poison(E_OUTOFMEMORY);
        }
        verifiedHash = hash;
        return S_OK;
    }

    HRESULT end()
    {
        if (!initialized_ || !active_)
            return R5_UNEXPECTED;
        if (FAILED(brokenHr_))
            return brokenHr_;
        if (sealed_)
            return R5_UNEXPECTED;
        bool haveNormalVertices = false;
        bool haveNormalIndices = false;
        bool haveAlternateVertices = false;
        bool haveAlternateIndices = false;
        for (const Entry& entry : entries_)
        {
            if (entry.alternate)
            {
                if (entry.indices)
                    haveAlternateIndices = true;
                else
                    haveAlternateVertices = true;
            }
            else
            {
                if (entry.indices)
                    haveNormalIndices = true;
                else
                    haveNormalVertices = true;
            }
        }
        if (!haveNormalVertices || !haveNormalIndices ||
            !haveAlternateVertices || !haveAlternateIndices)
        {
            poison(E_INVALIDARG);
            return E_INVALIDARG;
        }
        sealed_ = true;
        return S_OK;
    }

    HRESULT lookup(bool alternate, bool indices, UINT32 id,
        ID3D12Resource** borrowed, UINT64* bytes) const
    {
        if (borrowed == nullptr || bytes == nullptr)
            return E_POINTER;
        *borrowed = nullptr;
        *bytes = 0;
        if (!initialized_ || !active_ || !sealed_)
            return R5_UNEXPECTED;
        if (FAILED(brokenHr_))
            return brokenHr_;
        const Entry* entry = find(alternate, indices, id);
        if (entry == nullptr)
            return E_INVALIDARG;
        HRESULT hr = const_cast<Resources&>(resources_).get(entry->handle, borrowed);
        if (FAILED(hr))
            return hr;
        *bytes = entry->bytes;
        return S_OK;
    }

    // Telemetry accessors for r5_level_upload.h. Numeric results are UINT64.
    UINT64 bufferCount() const { return entries_.size(); }

    UINT64 geometryBytes() const
    {
        UINT64 total = 0;
        for (const Entry& entry : entries_)
            total += entry.bytes;
        return total;
    }

    Handle firstHandle() const
    {
        if (entries_.empty())
            return Handle{};
        return entries_.front().handle;
    }

    // Proves the registry rejected a captured pre-unload handle: true only
    // when `old` gets E_INVALIDARG/null while the current first handle gets
    // S_OK/nonnull, with both on the same slot at different generations.
    // A zero-generation handle was never valid, so it is never "old".
    bool rejectsOld(Handle old)
    {
        if (entries_.empty())
            return false;
        const Handle current = entries_.front().handle;
        if (old.generation == 0 || old.index != current.index ||
            old.generation == current.generation)
        {
            return false;
        }
        ID3D12Resource* stale = nullptr;
        if (resources_.get(old, &stale) != E_INVALIDARG || stale != nullptr)
            return false;
        ID3D12Resource* live = nullptr;
        return resources_.get(current, &live) == S_OK && live != nullptr;
    }

    // The caller has first waited for the shared queue to become idle.
    HRESULT unloadIdle()
    {
        if (!initialized_ || !active_)
            return R5_UNEXPECTED;
        const HRESULT hr = resources_.clearIdle();
        if (FAILED(hr))
            return hr;
        reset();
        return S_OK;
    }

    // The caller has first waited for the device queue to become idle.
    void reset() noexcept
    {
        list_.Reset();
        allocator_.Reset();
        releasePending();
        arena_.reset();
        resources_.reset();
        entries_.clear();
        initialized_ = false;
        active_ = false;
        sealed_ = false;
        brokenHr_ = S_OK;
    }

private:
    struct Entry
    {
        bool alternate;
        bool indices;
        UINT32 id;
        Handle handle;
        UINT32 bytes;
    };

    static HRESULT createReadbackResource(ID3D12Device* device, UINT64 bytes,
        ID3D12Resource** out)
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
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
            &heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
            nullptr, IID_PPV_ARGS(out));
    }

    HRESULT createReadback(ID3D12Device* device, UINT64 bytes)
    {
        if (pendingReadback_)
            return R5_UNEXPECTED;
        return createReadbackResource(device, bytes, &pendingReadback_);
    }

    HRESULT poison(HRESULT hr)
    {
        if (SUCCEEDED(brokenHr_) && FAILED(hr))
            brokenHr_ = hr;
        return hr;
    }

    HRESULT abandonList(HRESULT hr)
    {
        const HRESULT closeHr = list_->Close();
        poison(hr);
        if (FAILED(closeHr))
            poison(closeHr);
        return hr;
    }

    void releasePending() noexcept
    {
        if (pendingCpu_ != nullptr && pendingReadback_)
        {
            const D3D12_RANGE wrote{ 0, 0 };
            pendingReadback_->Unmap(0, &wrote);
        }
        pendingCpu_ = nullptr;
        pendingBytes_ = 0;
        pendingReadback_.Reset();
    }

    const Entry* find(bool alternate, bool indices, UINT32 id) const
    {
        for (const Entry& entry : entries_)
        {
            if (entry.alternate == alternate && entry.indices == indices && entry.id == id)
                return &entry;
        }
        return nullptr;
    }

    static UINT64 fnv1a64(const void* data, SIZE_T bytes)
    {
        const auto* cursor = static_cast<const unsigned char*>(data);
        constexpr UINT64 offset = 14695981039346656037ull;
        constexpr UINT64 prime = 1099511628211ull;
        UINT64 hash = offset;
        for (SIZE_T i = 0; i < bytes; ++i)
        {
            hash ^= cursor[i];
            hash *= prime;
        }
        return hash;
    }

    Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator_;
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> list_;
    Microsoft::WRL::ComPtr<ID3D12Resource> pendingReadback_;
    void* pendingCpu_ = nullptr;
    UINT32 pendingBytes_ = 0;
    FrameArena arena_;
    Resources resources_;
    std::vector<Entry> entries_;
    HRESULT brokenHr_ = S_OK;
    bool initialized_ = false;
    bool active_ = false;
    bool sealed_ = false;
};

// Backend-only borrowed resource lookup. The resource and size remain valid
// until levelUnload(), while the returned pointer itself is non-owning.
HRESULT levelLookup(bool alternate, bool indices, UINT32 id,
    ID3D12Resource** borrowed, UINT64* bytes);

} // namespace r5::native
