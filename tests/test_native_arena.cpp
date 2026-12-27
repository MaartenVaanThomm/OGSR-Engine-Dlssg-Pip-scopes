#include "mini_test.h"

#include "../ogsr_engine/Layers/xrRenderDX10/r5_native_arena.h"

#include <dxgi1_4.h>

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")

// A frame larger than the first page grows instead of failing (the GA rain
// route died at 16 MiB). Uses the WARP device. Claude Sonnet 5.6.
TEST(NativeArena, OverflowGrowsInsteadOfFailing)
{
    using Microsoft::WRL::ComPtr;
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))));
    CHECK(SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))));
    CHECK(SUCCEEDED(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))));
    if (!device)
        return;

    r5::native::FrameArena arena;
    CHECK(SUCCEEDED(arena.init(device.Get(), 64 * 1024, 4)));
    for (int frame = 1; frame <= 2; ++frame)
    {
        CHECK(SUCCEEDED(arena.begin(static_cast<UINT64>(frame - 1))));
        D3D12_GPU_VIRTUAL_ADDRESS previous = 0;
        for (int draw = 0; draw < 40; ++draw) // 480 KiB into a 64 KiB page
        {
            r5::native::UploadSlice slice{};
            const HRESULT hr = arena.upload(12288, 256, slice);
            CHECK(SUCCEEDED(hr));
            if (FAILED(hr))
                return;
            slice.cpu[12287] = 1;
            CHECK(slice.gpu != previous && slice.offset + slice.size <= 64 * 1024);
            previous = slice.gpu;
        }
        CHECK(arena.usedBytes() >= 40 * 12288);
        CHECK_EQ(arena.pageCount(), 8u); // the second frame reuses the pages
        CHECK(SUCCEEDED(arena.seal(static_cast<UINT64>(frame))));
    }

    // The bound stays: past 16 pages it still reports out of memory.
    CHECK(SUCCEEDED(arena.begin(2)));
    HRESULT last = S_OK;
    for (int draw = 0; draw < 200 && SUCCEEDED(last); ++draw)
    {
        r5::native::UploadSlice slice{};
        last = arena.upload(12288, 256, slice);
    }
    CHECK_EQ(last, E_OUTOFMEMORY);
}
