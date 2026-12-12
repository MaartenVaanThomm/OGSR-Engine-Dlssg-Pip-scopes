#include <windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <stdexcept>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {
constexpr UINT width = 64, height = 64;
void check(HRESULT hr, const char* operation) {
    if (FAILED(hr)) {
        char message[160];
        std::snprintf(message, sizeof(message), "%s failed: HRESULT 0x%08lX", operation, static_cast<unsigned long>(hr));
        throw std::runtime_error(message);
    }
}
struct Handle {
    HANDLE value = nullptr;
    ~Handle() { if (value) CloseHandle(value); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle() = default;
};
void validation( ID3D12InfoQueue* queue) {
    bool failed = false;
    const auto count = queue->GetNumStoredMessagesAllowedByRetrievalFilter();
    for (UINT64 i = 0; i < count; ++i) {
        SIZE_T size = 0;
        check(queue->GetMessage(i, nullptr, &size), "GetMessage size");
        std::vector<std::uint8_t> bytes(size);
        auto* msg = reinterpret_cast<D3D12_MESSAGE*>(bytes.data());
        check(queue->GetMessage(i, msg, &size), "GetMessage");
        if (msg->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION || msg->Severity == D3D12_MESSAGE_SEVERITY_ERROR) {
            std::fprintf(stderr, "D3D12 validation severity %d: %s\n", static_cast<int>(msg->Severity), msg->pDescription);
            failed = true;
        } else if (msg->Severity == D3D12_MESSAGE_SEVERITY_WARNING) {
            std::fprintf(stderr, "D3D12 warning: %s\n", msg->pDescription);
        }
    }
    queue->ClearStoredMessages();
    if (failed) throw std::runtime_error("D3D12 validation reported errors");
}
void run(bool warp, unsigned repeat) {
    ComPtr<ID3D12Debug> debug;
    check(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)), "D3D12 debug layer (install Windows Graphics Tools)");
    debug->EnableDebugLayer();
    ComPtr<IDXGIFactory4> factory;
    check(CreateDXGIFactory2(DXGI_CREATE_FACTORY_DEBUG, IID_PPV_ARGS(&factory)), "CreateDXGIFactory2");
    ComPtr<IDXGIAdapter1> adapter;
    if (warp) {
        check(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter)), "EnumWarpAdapter");
    } else {
        for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
            DXGI_ADAPTER_DESC1 desc{};
            check(adapter->GetDesc1(&desc), "GetDesc1");
            if (!(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), nullptr))) break;
            adapter.Reset();
        }
        if (!adapter) throw std::runtime_error("No D3D12 hardware adapter found");
    }
    DXGI_ADAPTER_DESC1 desc{};
    check(adapter->GetDesc1(&desc), "GetDesc1");
    std::printf("Adapter: %ls (%s)\n", desc.Description, warp ? "WARP" : "hardware");
    std::printf("D3D12 debug layer: enabled; repeats: %u\n", repeat);
    ComPtr<ID3D12Device> device;
    check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)), "D3D12CreateDevice");
    ComPtr<ID3D12InfoQueue> info;
    check(device.As(&info), "ID3D12InfoQueue");
    D3D12_COMMAND_QUEUE_DESC queue_desc{};
    queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ComPtr<ID3D12CommandQueue> queue;
    check(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue)), "CreateCommandQueue");
    ComPtr<ID3D12CommandAllocator> allocator;
    check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)), "CreateCommandAllocator");
    ComPtr<ID3D12GraphicsCommandList> list;
    check(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "CreateCommandList");
    ComPtr<ID3D12Fence> fence;
    check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "CreateFence");
    Handle event;
    event.value = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!event.value) throw std::runtime_error("CreateEvent failed");
    D3D12_DESCRIPTOR_HEAP_DESC heap_desc{};
    heap_desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    heap_desc.NumDescriptors = 1;
    ComPtr<ID3D12DescriptorHeap> heap;
    check(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap)), "CreateDescriptorHeap");
    D3D12_HEAP_PROPERTIES default_heap{};
    default_heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC texture_desc{};
    texture_desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texture_desc.Width = width;
    texture_desc.Height = height;
    texture_desc.DepthOrArraySize = 1;
    texture_desc.MipLevels = 1;
    texture_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    texture_desc.SampleDesc.Count = 1;
    texture_desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    texture_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    ComPtr<ID3D12Resource> target;
    check(device->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &texture_desc, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&target)), "Create target");
    const auto rtv = heap->GetCPUDescriptorHandleForHeapStart();
    device->CreateRenderTargetView(target.Get(), nullptr, rtv);
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT rows = 0;
    UINT64 row_size = 0, total = 0;
    device->GetCopyableFootprints(&texture_desc, 0, 1, 0, &footprint, &rows, &row_size, &total);
    D3D12_HEAP_PROPERTIES readback_heap{};
    readback_heap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC buffer_desc{};
    buffer_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buffer_desc.Width = total;
    buffer_desc.Height = 1;
    buffer_desc.DepthOrArraySize = 1;
    buffer_desc.MipLevels = 1;
    buffer_desc.SampleDesc.Count = 1;
    buffer_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> readback;
    check(device->CreateCommittedResource(&readback_heap, D3D12_HEAP_FLAG_NONE, &buffer_desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback)), "Create readback");
    constexpr std::array<std::array<std::uint8_t, 4>, 2> colors{{{{17, 83, 149, 211}}, {{231, 42, 106, 73}}}};
    for (unsigned frame = 0; frame < repeat; ++frame) {
        if (frame) {
            check(allocator->Reset(), "Reset allocator");
            check(list->Reset(allocator.Get(), nullptr), "Reset list");
        }
        const auto& expected = colors[frame % colors.size()];
        float clear[4];
        for (unsigned c = 0; c < 4; ++c) clear[c] = expected[c] / 255.0f;
        list->ClearRenderTargetView(rtv, clear, 0, nullptr);
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource = target.Get();
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
        list->ResourceBarrier(1, &barrier);
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = target.Get();
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = readback.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint = footprint;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(1, &barrier);
        check(list->Close(), "Close list");
        ID3D12CommandList* lists[] = {list.Get()};
        queue->ExecuteCommandLists(1, lists);
        const UINT64 value = static_cast<UINT64>(frame) + 1;
        check(queue->Signal(fence.Get(), value), "Signal fence");
        if (fence->GetCompletedValue() < value) {
            check(fence->SetEventOnCompletion(value, event.value), "SetEventOnCompletion");
            if (WaitForSingleObject(event.value, INFINITE) != WAIT_OBJECT_0) throw std::runtime_error("Fence wait failed");
        }
        check(device->GetDeviceRemovedReason(), "Device removed");
        validation(info.Get());
        void* mapped = nullptr;
        D3D12_RANGE read_range{static_cast<SIZE_T>(footprint.Offset), static_cast<SIZE_T>(total)};
        check(readback->Map(0, &read_range, &mapped), "Map readback");
        const auto* data = static_cast<const std::uint8_t*>(mapped) + footprint.Offset;
        bool mismatch = false;
        for (UINT y = 0; y < height && !mismatch; ++y) for (UINT x = 0; x < width; ++x) {
            const auto* pixel = data + static_cast<size_t>(y) * footprint.Footprint.RowPitch + x * 4;
            if (std::memcmp(pixel, expected.data(), 4) != 0) {
                std::fprintf(stderr, "Frame %u pixel (%u,%u): got %u,%u,%u,%u expected %u,%u,%u,%u\n", frame, x, y, pixel[0], pixel[1], pixel[2], pixel[3], expected[0], expected[1], expected[2], expected[3]);
                mismatch = true;
                break;
            }
        }
        D3D12_RANGE no_write{0, 0};
        readback->Unmap(0, &no_write);
        if (mismatch) throw std::runtime_error("Pixel mismatch");
    }
    validation(info.Get());
    std::printf("PASS: %u clears and full 64x64 RGBA8 readbacks, reused target\n", repeat);
}
}
int main(int argc, char** argv) {
    try {
        bool warp = true, adapter_set = false;
        unsigned repeat = 8;
        for (int i = 1; i < argc; ++i) {
            if (std::strcmp(argv[i], "--warp") == 0 || std::strcmp(argv[i], "--hardware") == 0) {
                if (adapter_set) throw std::runtime_error("Choose one adapter mode");
                adapter_set = true;
                warp = std::strcmp(argv[i], "--warp") == 0;
            } else if (std::strcmp(argv[i], "--repeat") == 0 && i + 1 < argc) {
                const char* arg = argv[++i];
                char* end = nullptr;
                unsigned long n = std::strtoul(arg, &end, 10);
                if (!*arg || *end || *arg == '-' || n == 0 || n > 10000) throw std::runtime_error("Repeat must be 1..10000");
                repeat = static_cast<unsigned>(n);
            } else throw std::runtime_error("Usage: native12_smoke [--warp|--hardware] [--repeat 1..10000]");
        }
        run(warp, repeat);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
