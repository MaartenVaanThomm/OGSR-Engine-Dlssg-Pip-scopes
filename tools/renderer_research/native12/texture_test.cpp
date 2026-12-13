// texture_test.cpp — standalone D3D12 diagnostic for r5 native level-texture
// upload (ogsr_engine/Layers/xrRenderDX10/r5_native_textures.h on top of
// ogsr_engine/Include/level_texture.h). No engine build, no game assets; all
// pixel data is synthetic. Merged from the coordinator's two private
// synthetic probes (n4-preflight catalog family, n4-sample sampler family).
//
// Both families share ONE debug-enabled device, one direct queue, one fence
// and one event, and run back to back:
//
// Family A (catalog): two epochs x all 24 level_texture::Format values x
//   5 mips each.
//   - exact enum -> DXGI mapping, checked through the created resource and
//     its SRV descriptor, pinned by static_asserts on the numeric DXGI codes;
//   - block-rounded BC sizes (28x20) and non-power-of-two uncompressed sizes
//     (27x19), both shrinking to 1x1 after 5 halvings, with +13-byte row
//     padding excluded from the hash;
//   - every upload verified by the header's GPU readback and again against
//     an independent CPU FNV-1a 64 hash of the same active bytes;
//   - after sealing: descriptor tables (>= 24 SRVs, exactly 1 sampler) and
//     per-id lookup (resource, descriptor format, 5 mip levels, CPU+GPU
//     handles non-null);
//   - after unloadIdle(): lookup of the retired id 0 must fail (stale).
//
// Family B (sampler): a compute shader samples an RGBA8 (linear) and an
//   RGBA8_SRGB twin through the shared sampler (anisotropy 16, mip bias
//   -0.5) at explicit LOD inputs 0/1/2/0/1.5/2.5. The effective LOD
//   (lod + bias) blends two mip levels; sample 3 uses uv (1.125,-0.875) to
//   prove WRAP addressing together with a negative effective LOD (clamped
//   to mip 0). Expected values: linear = mean of the blended mip bytes /
//   255 (tolerance 1e-5); sRGB = mean of the sRGB-decoded bytes (tolerance
//   2e-3). Derivation in TEXTURE_TEST.md.
//
// --wrong-bias negative control: the ONLY change is the sampler mip bias
//   (0 instead of -0.5). Expectations are unchanged, so family B must fail
//   and the process must exit 1 — proof that the checks detect a
//   misconfigured sampler instead of echoing whatever the GPU returns.
//
// Failure policy: any failed expectation, debug-layer error/warning,
// discarded info-queue message or device removal fails the run (exit 1);
// every failure is logged and, where safe, the run continues to collect
// more. No info filter is ever set: all stored messages are drained and
// counted at the end. Exit codes: 0 = pass; 1 = test failure (also the
// intended --wrong-bias outcome); 2 = environment problem (software
// adapter, bad arguments).
//
// Build (compile/link only, outputs in TEMP) from the checkout root:
//   cl /nologo /W4 /WX /DNOMINMAX /std:c++20 /EHsc `
//     tools\renderer_research\native12\texture_test.cpp `
//     /Fo"$env:TEMP\texture_test.obj" /Fe"$env:TEMP\texture_test.exe" `
//     /link d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib
// Run under the T3 GPU mutex; see TEXTURE_TEST.md.

#include "../../../ogsr_engine/Layers/xrRenderDX10/r5_native_textures.h"

#include <windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <stdexcept>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

constexpr unsigned kFormatCount =
    static_cast<unsigned>(level_texture::Format::Invalid);

// Reference DXGI mapping in level_texture::Format enum order. The numeric
// static_asserts pin every entry to the code the source probes used, so a
// renamed or reordered enum member cannot silently shift the reference.
constexpr DXGI_FORMAT kExpectedFormats[kFormatCount] = {
    DXGI_FORMAT_BC1_UNORM,       DXGI_FORMAT_BC1_UNORM_SRGB,
    DXGI_FORMAT_BC2_UNORM,       DXGI_FORMAT_BC2_UNORM_SRGB,
    DXGI_FORMAT_BC3_UNORM,       DXGI_FORMAT_BC3_UNORM_SRGB,
    DXGI_FORMAT_BC4_UNORM,       DXGI_FORMAT_BC4_SNORM,
    DXGI_FORMAT_BC5_UNORM,       DXGI_FORMAT_BC5_SNORM,
    DXGI_FORMAT_BC6H_UF16,       DXGI_FORMAT_BC6H_SF16,
    DXGI_FORMAT_BC7_UNORM,       DXGI_FORMAT_BC7_UNORM_SRGB,
    DXGI_FORMAT_R8G8B8A8_UNORM,  DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
    DXGI_FORMAT_B8G8R8A8_UNORM,  DXGI_FORMAT_B8G8R8A8_UNORM_SRGB,
    DXGI_FORMAT_B8G8R8X8_UNORM,  DXGI_FORMAT_B8G8R8X8_UNORM_SRGB,
    DXGI_FORMAT_R8_UNORM,        DXGI_FORMAT_R8G8_UNORM,
    DXGI_FORMAT_A8_UNORM,        DXGI_FORMAT_R16G16B16A16_FLOAT,
};

static_assert(kFormatCount == 24u, "expected 24 valid level_texture formats");
static_assert(static_cast<unsigned>(DXGI_FORMAT_BC1_UNORM) == 71u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_BC1_UNORM_SRGB) == 72u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_BC2_UNORM) == 74u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_BC2_UNORM_SRGB) == 75u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_BC3_UNORM) == 77u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_BC3_UNORM_SRGB) == 78u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_BC4_UNORM) == 80u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_BC4_SNORM) == 81u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_BC5_UNORM) == 83u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_BC5_SNORM) == 84u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_BC6H_UF16) == 95u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_BC6H_SF16) == 96u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_BC7_UNORM) == 98u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_BC7_UNORM_SRGB) == 99u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_R8G8B8A8_UNORM) == 28u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) == 29u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_B8G8R8A8_UNORM) == 87u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) == 91u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_B8G8R8X8_UNORM) == 88u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_B8G8R8X8_UNORM_SRGB) == 93u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_R8_UNORM) == 61u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_R8G8_UNORM) == 49u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_A8_UNORM) == 65u, "dxgi code drift");
static_assert(static_cast<unsigned>(DXGI_FORMAT_R16G16B16A16_FLOAT) == 10u, "dxgi code drift");

// FNV-1a 64 reference constants, recomputed here over the synthetic bytes so
// the check does not repeat level_texture.h's own arithmetic.
constexpr std::uint64_t kFnvOffset = 14695981039346656037ull;
constexpr std::uint64_t kFnvPrime = 1099511628211ull;

int g_checks = 0;
int g_fails = 0;
int g_uploads = 0;
int g_epochs = 0;
int g_samples = 0;

#define EXPECT(cond, label)                                                    \
    do {                                                                       \
        ++g_checks;                                                            \
        if (!(cond)) {                                                         \
            ++g_fails;                                                         \
            std::printf("FAIL %s line=%d\n", label, __LINE__);                 \
        }                                                                      \
    } while (0)

#define EXPECT_HR(call, want, label)                                           \
    do {                                                                       \
        ++g_checks;                                                            \
        const HRESULT hrGot = (call);                                          \
        const HRESULT hrWant = (want);                                         \
        if (hrGot != hrWant) {                                                 \
            ++g_fails;                                                         \
            std::printf("FAIL %s line=%d hr=0x%08lX want=0x%08lX\n", label,   \
                __LINE__, static_cast<unsigned long>(hrGot),                   \
                static_cast<unsigned long>(hrWant));                           \
        }                                                                      \
    } while (0)

// Fatal HRESULT: later steps are meaningless, abort the run (main logs, exit 1).
[[noreturn]] void Fatal(const char* op, HRESULT hr)
{
    std::printf("FATAL %s hr=0x%08lX\n", op, static_cast<unsigned long>(hr));
    throw std::runtime_error(op);
}

void CheckHR(HRESULT hr, const char* op)
{
    if (FAILED(hr))
        Fatal(op, hr);
}

// Cannot run on this machine at all (e.g. no hardware adapter).
struct EnvironmentFailure : std::runtime_error {
    explicit EnvironmentFailure(const char* what) : std::runtime_error(what) {}
};

struct EventHandle {
    HANDLE value = nullptr;
    ~EventHandle() { if (value != nullptr) CloseHandle(value); }
    EventHandle(const EventHandle&) = delete;
    EventHandle& operator=(const EventHandle&) = delete;
    EventHandle() = default;
};

// One debug device shared by both families, plus the queue/fence/event the
// upload API borrows. fenceNext is monotonic across epochs and families.
struct Context {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12InfoQueue> info;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    EventHandle event;
    UINT64 fenceNext = 1;
};

void CreateContext(Context& ctx)
{
    ComPtr<ID3D12Debug> debug;
    CheckHR(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)), "debug-interface");
    // This SDK declares EnableDebugLayer as void (as do every other native12
    // test here); if the debug layer is not installable at all, the QI above
    // already fails the run.
    debug->EnableDebugLayer();

    ComPtr<IDXGIFactory4> factory;
    CheckHR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "factory");
    ComPtr<IDXGIAdapter1> adapter;
    CheckHR(factory->EnumAdapters1(0, &adapter), "enum-adapter");
    DXGI_ADAPTER_DESC1 desc{};
    CheckHR(adapter->GetDesc1(&desc), "adapter-desc");
    std::printf("adapter=%04x:%04x\n", static_cast<unsigned>(desc.VendorId),
        static_cast<unsigned>(desc.DeviceId));
    if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0)
        throw EnvironmentFailure("software adapter: this test needs hardware");

    CheckHR(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0,
        IID_PPV_ARGS(&ctx.device)), "create-device");
    CheckHR(ctx.device.As(&ctx.info), "info-queue");
    // No message severity/retrieval filter and no count limit is ever set:
    // every stored debug message is drained and counted at the end.
    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    CheckHR(ctx.device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&ctx.queue)),
        "create-queue");
    CheckHR(ctx.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&ctx.fence)),
        "create-fence");
    ctx.event.value = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (ctx.event.value == nullptr)
        Fatal("create-event", HRESULT_FROM_WIN32(GetLastError()));
}

// ---------------------------------------------------------------- family A

// One synthetic mip: pattern bytes in the active area, zero padding after
// rowPitch. The hash argument accumulates FNV-1a over the active bytes.
struct PatternStorage {
    std::vector<std::uint8_t> bytes;
    std::uint32_t rowPitch = 0;
};

void FillPattern(PatternStorage& mip, std::uint32_t rowBytes, std::uint32_t rows,
    std::uint32_t salt, std::uint64_t& hash)
{
    mip.rowPitch = rowBytes + 13;
    mip.bytes.assign(static_cast<size_t>(mip.rowPitch) * rows, 0);
    for (std::uint32_t y = 0; y < rows; ++y) {
        for (std::uint32_t x = 0; x < rowBytes; ++x) {
            const std::uint8_t b = static_cast<std::uint8_t>(x * 17u + y * 43u + salt);
            mip.bytes[static_cast<size_t>(y) * mip.rowPitch + x] = b;
            hash = (hash ^ b) * kFnvPrime;
        }
    }
}

// Builds the 5-mip image for one catalog entry (mip j is w>>j, h>>j) and the
// expected FNV-1a hash of all active bytes. `stores` owns the mip buffers and
// must outlive the upload. Returns false if level_texture rejects the layout
// (a catalog-header regression).
bool BuildCatalogImage(level_texture::Image& image,
    std::deque<PatternStorage>& stores, std::uint32_t id, std::uint32_t epoch,
    std::uint64_t& expectedHash)
{
    const level_texture::Format format = static_cast<level_texture::Format>(id);
    // BC formats get block-friendly sizes; the uncompressed tail gets
    // non-power-of-two sizes. Both chains end at 1x1 after 5 halvings.
    const std::uint32_t width = id < 14u ? 28u : 27u;
    const std::uint32_t height = id < 14u ? 20u : 19u;
    image = level_texture::Image{};
    image.id = id;
    image.width = width;
    image.height = height;
    image.format = format;

    expectedHash = kFnvOffset;
    std::uint32_t mipWidth = width;
    std::uint32_t mipHeight = height;
    for (std::uint32_t j = 0; j < 5u; ++j) {
        std::uint32_t rowBytes = 0;
        std::uint32_t rows = 0;
        if (!level_texture::layout(format, mipWidth, mipHeight, rowBytes, rows))
            return false;
        PatternStorage& store = stores.emplace_back();
        FillPattern(store, rowBytes, rows,
            j * 103u + id * 31u + epoch * 19u, expectedHash);
        level_texture::Mip mip{};
        mip.width = mipWidth;
        mip.height = mipHeight;
        mip.data = store.bytes.data();
        mip.rowPitch = store.rowPitch;
        mip.slicePitch = store.bytes.size();
        image.mips.push_back(mip);
        mipWidth = mipWidth > 1u ? mipWidth >> 1 : 1u;
        mipHeight = mipHeight > 1u ? mipHeight >> 1 : 1u;
    }
    return true;
}

void RunCatalogEpoch(Context& ctx, r5::native::TextureUpload& reg,
    std::uint32_t epoch, const level_texture::Sampler& sampler)
{
    EXPECT_HR(reg.begin(ctx.device.Get(), kFormatCount, sampler), S_OK,
        "catalog-begin");
    if (!reg.active())
        return; // begin failed; this epoch cannot continue

    for (std::uint32_t id = 0; id < kFormatCount; ++id) {
        const level_texture::Format format =
            static_cast<level_texture::Format>(id);
        level_texture::Image image{};
        // deque: references to earlier mip buffers stay valid while later
        // mips are appended.
        std::deque<PatternStorage> stores;
        std::uint64_t expectedHash = 0;
        if (!BuildCatalogImage(image, stores, id, epoch, expectedHash)) {
            ++g_checks;
            ++g_fails;
            std::printf("FAIL catalog-layout id=%u line=%d\n", id, __LINE__);
            continue;
        }

        std::printf("epoch=%u id=%u format=%s ", epoch, id,
            level_texture::formatName(format));
        std::fflush(stdout);
        std::uint64_t verified = 0;
        const HRESULT hr = reg.upload(ctx.device.Get(), ctx.queue.Get(),
            ctx.fence.Get(), ctx.event.value, ctx.fenceNext, image, verified);
        ++g_checks;
        if (hr != S_OK) {
            ++g_fails;
            std::printf("catalog-upload id=%u hr=0x%08lX\n", id,
                static_cast<unsigned long>(hr));
            continue;
        }
        ++g_uploads;
        if (verified != expectedHash) {
            ++g_fails;
            std::printf("FAIL catalog-hash id=%u got=%016llX want=%016llX\n",
                id, static_cast<unsigned long long>(verified),
                static_cast<unsigned long long>(expectedHash));
        } else {
            std::printf("verified=%016llX\n",
                static_cast<unsigned long long>(verified));
        }
    }

    EXPECT_HR(reg.end(), S_OK, "catalog-end");

    ID3D12DescriptorHeap* srvHeap = nullptr;
    ID3D12DescriptorHeap* samplerHeap = nullptr;
    const HRESULT tablesHr = reg.tables(&srvHeap, &samplerHeap);
    ++g_checks;
    if (tablesHr != S_OK || srvHeap == nullptr || samplerHeap == nullptr) {
        ++g_fails;
        std::printf("FAIL catalog-tables line=%d hr=0x%08lX\n", __LINE__,
            static_cast<unsigned long>(tablesHr));
    } else {
        EXPECT(srvHeap->GetDesc().NumDescriptors >= kFormatCount,
            "catalog-srv-count");
        EXPECT(samplerHeap->GetDesc().NumDescriptors == 1, "catalog-sampler-count");
    }

    for (std::uint32_t id = 0; id < kFormatCount; ++id) {
        ID3D12Resource* texture = nullptr;
        D3D12_SHADER_RESOURCE_VIEW_DESC view{};
        D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
        D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
        const HRESULT hr = reg.lookup(id, &texture, &view, &cpu, &gpu);
        ++g_checks;
        if (hr != S_OK || texture == nullptr) {
            ++g_fails;
            std::printf("FAIL catalog-lookup id=%u line=%d hr=0x%08lX\n", id,
                __LINE__, static_cast<unsigned long>(hr));
            continue;
        }
        const D3D12_RESOURCE_DESC resourceDesc = texture->GetDesc();
        ++g_checks;
        if (cpu.ptr == 0 || gpu.ptr == 0 ||
            view.Format != resourceDesc.Format ||
            static_cast<unsigned>(view.Format) !=
                static_cast<unsigned>(kExpectedFormats[id]) ||
            view.Texture2D.MipLevels != 5 || resourceDesc.MipLevels != 5) {
            ++g_fails;
            std::printf("FAIL catalog-lookup-fields id=%u fmt=%u want=%u "
                "mips=%u/%u\n", id, static_cast<unsigned>(view.Format),
                static_cast<unsigned>(kExpectedFormats[id]),
                view.Texture2D.MipLevels,
                static_cast<unsigned>(resourceDesc.MipLevels));
        }
    }

    EXPECT_HR(reg.unloadIdle(), S_OK, "catalog-unload");

    // Stale check: after unload the registry is empty and the retired id
    // must no longer resolve (the source probe failed if it did).
    ID3D12Resource* texture = nullptr;
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
    D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
    const HRESULT staleHr = reg.lookup(0, &texture, &view, &cpu, &gpu);
    ++g_checks;
    if (SUCCEEDED(staleHr)) {
        ++g_fails;
        std::printf("FAIL catalog-stale hr=0x%08lX\n",
            static_cast<unsigned long>(staleHr));
    }
    ++g_epochs;
}

// ---------------------------------------------------------------- family B

// sRGB EOTF. All reference bytes (64/128/192 over 255) sit above the 0.04045
// knee, so the pow branch is what the source probes used; the guard keeps the
// reference correct for any input.
double SrgbToLinear(double v)
{
    return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}

// Mip bytes of the 4x4 twin, little-endian RGBA: mip0 corner texel 128 with
// the rest 1, mip1 all 64, mip2 the single 192 texel.
const std::uint32_t kSamplerMip0[16] = {
    0xff808080, 0xff010101, 0xff010101, 0xff010101,
    0xff010101, 0xff010101, 0xff010101, 0xff010101,
    0xff010101, 0xff010101, 0xff010101, 0xff010101,
    0xff010101, 0xff010101, 0xff010101, 0xff010101,
};
const std::uint32_t kSamplerMip1[4] = {
    0xff404040, 0xff404040, 0xff404040, 0xff404040,
};
const std::uint32_t kSamplerMip2 = 0xffc0c0c0;

// For each sample: the mip bytes texture a (linear) and texture b (sRGB) see,
// in either order — the expected values are means of the pair. With the
// -0.5 bias the effective LODs are -0.5/0.5/1.5/-0.5/1.0/2.0, so samples
// 1..2 blend two mip levels (negative effective LOD clamps to mip 0).
// With --wrong-bias (bias 0) samples 1, 2 and 4 diverge from these means.
const int kBytesA[6] = { 128, 64, 192, 128, 64, 192 };
const int kBytesB[6] = { 128, 128, 64, 128, 64, 192 };

const char* const kComputeShader = R"HLSL(
Texture2D<float4> a : register(t0);   // RGBA8, linear
Texture2D<float4> b : register(t1);   // RGBA8_SRGB
SamplerState s : register(s0);
RWStructuredBuffer<float2> outputData : register(u0);

// Explicit LOD inputs 0/1/2/0/1.5/2.5. Sample 3 moves uv to (1.125,-0.875):
// WRAP addressing maps it back to (0.125,0.125), and the sampler bias makes
// the effective LOD negative (clamped to mip 0).
static const float2 kUv[6] = {
    float2(0.125, 0.125), float2(0.125, 0.125), float2(0.125, 0.125),
    float2(1.125, -0.875), float2(0.125, 0.125), float2(0.125, 0.125) };
static const float kLod[6] = { 0.0, 1.0, 2.0, 0.0, 1.5, 2.5 };

[numthreads(1, 1, 1)]
void main() {
    [unroll]
    for (int i = 0; i < 6; ++i) {
        outputData[i] = float2(a.SampleLevel(s, kUv[i], kLod[i]).r,
                               b.SampleLevel(s, kUv[i], kLod[i]).r);
    }
}
)HLSL";

void RunSamplerFamily(Context& ctx, const level_texture::Sampler& sampler)
{
    r5::native::TextureUpload reg;
    EXPECT_HR(reg.begin(ctx.device.Get(), 2, sampler), S_OK, "sampler-begin");
    if (!reg.active())
        return;

    for (std::uint32_t id = 0; id < 2u; ++id) {
        level_texture::Image image{};
        image.id = id;
        image.width = 4;
        image.height = 4;
        image.format = id == 0u ? level_texture::Format::RGBA8
                                : level_texture::Format::RGBA8_SRGB;
        image.mips = {
            level_texture::Mip{ 4, 4,
                reinterpret_cast<const std::uint8_t*>(kSamplerMip0), 16, 64 },
            level_texture::Mip{ 2, 2,
                reinterpret_cast<const std::uint8_t*>(kSamplerMip1), 8, 16 },
            level_texture::Mip{ 1, 1,
                reinterpret_cast<const std::uint8_t*>(&kSamplerMip2), 4, 4 },
        };
        std::uint64_t verified = 0;
        const HRESULT hr = reg.upload(ctx.device.Get(), ctx.queue.Get(),
            ctx.fence.Get(), ctx.event.value, ctx.fenceNext, image, verified);
        ++g_checks;
        if (hr != S_OK) {
            ++g_fails;
            std::printf("sampler-upload id=%u hr=0x%08lX\n", id,
                static_cast<unsigned long>(hr));
            return; // the registry is poisoned; family B cannot continue
        }
        ++g_uploads;
    }
    EXPECT_HR(reg.end(), S_OK, "sampler-end");

    ID3D12DescriptorHeap* srvHeap = nullptr;
    ID3D12DescriptorHeap* samplerHeap = nullptr;
    const HRESULT tablesHr = reg.tables(&srvHeap, &samplerHeap);
    ++g_checks;
    if (tablesHr != S_OK || srvHeap == nullptr || samplerHeap == nullptr) {
        ++g_fails;
        std::printf("FAIL sampler-tables line=%d hr=0x%08lX\n", __LINE__,
            static_cast<unsigned long>(tablesHr));
        return;
    }

    // Root signature: two SRV tables (t0/t1), one sampler table (s0), one UAV.
    D3D12_DESCRIPTOR_RANGE ranges[] = {
        { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0 },
        { D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 1, 0, 0, 0 },
    };
    D3D12_ROOT_PARAMETER rootParams[3]{};
    for (UINT i = 0; i < 2u; ++i) {
        rootParams[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        rootParams[i].DescriptorTable = { 1, &ranges[i] };
    }
    rootParams[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    rootParams[2].Descriptor = { 0, 0 };
    D3D12_ROOT_SIGNATURE_DESC rootDesc{ 3, rootParams, 0, nullptr,
        D3D12_ROOT_SIGNATURE_FLAG_NONE };
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> errors;
    CheckHR(D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1,
        &blob, &errors), "serialize-root-signature");
    ComPtr<ID3D12RootSignature> root;
    CheckHR(ctx.device->CreateRootSignature(0, blob->GetBufferPointer(),
        blob->GetBufferSize(), IID_PPV_ARGS(&root)), "create-root-signature");

    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> compileErrors;
    CheckHR(D3DCompile(kComputeShader, std::strlen(kComputeShader), nullptr,
        nullptr, nullptr, "main", "cs_5_0", 0, 0, &code, &compileErrors),
        "compile-shader");
    D3D12_COMPUTE_PIPELINE_STATE_DESC pipelineDesc{};
    pipelineDesc.pRootSignature = root.Get();
    pipelineDesc.CS = { code->GetBufferPointer(), code->GetBufferSize() };
    ComPtr<ID3D12PipelineState> pipeline;
    CheckHR(ctx.device->CreateComputePipelineState(&pipelineDesc,
        IID_PPV_ARGS(&pipeline)), "create-pipeline");

    // 6 x float2 output: default-heap UAV plus a readback twin.
    D3D12_RESOURCE_DESC bufferDesc{};
    bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bufferDesc.Width = 48;
    bufferDesc.Height = 1;
    bufferDesc.DepthOrArraySize = 1;
    bufferDesc.MipLevels = 1;
    bufferDesc.SampleDesc.Count = 1;
    bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    bufferDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    ComPtr<ID3D12Resource> uav;
    CheckHR(ctx.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
        &bufferDesc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&uav)),
        "create-uav");
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    bufferDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
    ComPtr<ID3D12Resource> readback;
    CheckHR(ctx.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
        &bufferDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
        IID_PPV_ARGS(&readback)), "create-readback");

    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    CheckHR(ctx.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
        IID_PPV_ARGS(&allocator)), "create-allocator");
    CheckHR(ctx.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
        allocator.Get(), pipeline.Get(), IID_PPV_ARGS(&list)), "create-list");

    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Transition = { uav.Get(), 0, D3D12_RESOURCE_STATE_COMMON,
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS };
    list->ResourceBarrier(1, &barrier);
    list->SetComputeRootSignature(root.Get());
    ID3D12DescriptorHeap* heaps[] = { srvHeap, samplerHeap };
    list->SetDescriptorHeaps(2, heaps);
    for (UINT i = 0; i < 2u; ++i)
        list->SetComputeRootDescriptorTable(i,
            heaps[i]->GetGPUDescriptorHandleForHeapStart());
    list->SetComputeRootUnorderedAccessView(2, uav->GetGPUVirtualAddress());
    list->Dispatch(1, 1, 1);
    barrier.Transition = { uav.Get(), 0, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
        D3D12_RESOURCE_STATE_COPY_SOURCE };
    list->ResourceBarrier(1, &barrier);
    list->CopyResource(readback.Get(), uav.Get());
    CheckHR(list->Close(), "close-list");

    ID3D12CommandList* lists[] = { list.Get() };
    // This SDK declares ExecuteCommandLists as void; the fail-closed gate is
    // the Signal + WaitForValue below (removal -> DXGI_ERROR_DEVICE_REMOVED,
    // 30 s timeout -> DXGI_ERROR_DEVICE_HUNG, both fail the run).
    ctx.queue->ExecuteCommandLists(1, lists);
    const UINT64 signalled = ctx.fenceNext;
    CheckHR(ctx.queue->Signal(ctx.fence.Get(), signalled), "signal-dispatch");
    ++ctx.fenceNext;
    const HRESULT waitHr = r5::WaitForValue(ctx.fence.Get(), signalled,
        ctx.event.value);
    ++g_checks;
    if (waitHr != S_OK) {
        ++g_fails;
        std::printf("FAIL sampler-wait line=%d hr=0x%08lX\n", __LINE__,
            static_cast<unsigned long>(waitHr));
        list.Reset();
        EXPECT_HR(reg.unloadIdle(), S_OK, "sampler-unload");
        return;
    }

    D3D12_RANGE readRange{ 0, 48 };
    D3D12_RANGE noRead{ 0, 0 };
    void* mapped = nullptr;
    CheckHR(readback->Map(0, &readRange, &mapped), "map-readback");
    const float* result = static_cast<const float*>(mapped);
    for (int i = 0; i < 6; ++i) {
        const double xa = kBytesA[i] / 255.0;
        const double xb = kBytesB[i] / 255.0;
        const double expectA = (xa + xb) / 2.0;
        const double expectB = (SrgbToLinear(xa) + SrgbToLinear(xb)) / 2.0;
        const double gotA = result[i * 2];
        const double gotB = result[i * 2 + 1];
        std::printf("sample %d expected %.8f %.8f actual %.8f %.8f\n", i,
            expectA, expectB, gotA, gotB);
        ++g_checks;
        ++g_samples;
        if (std::fabs(gotA - expectA) >= 1e-5) {
            ++g_fails;
            std::printf("FAIL sampler-linear sample=%d\n", i);
        }
        if (std::fabs(gotB - expectB) >= 2e-3) {
            ++g_fails;
            std::printf("FAIL sampler-srgb sample=%d\n", i);
        }
    }
    readback->Unmap(0, &noRead);

    // Release the executed list before the registry retires its textures.
    list.Reset();
    EXPECT_HR(reg.unloadIdle(), S_OK, "sampler-unload");
}

// ------------------------------------------------------------------- runner

struct DebugStats {
    unsigned messages = 0;
    unsigned faults = 0; // corruption, error or warning severity
    bool discarded = false;
    bool drainFailed = false;
};

DebugStats DrainInfo(ID3D12InfoQueue* queue)
{
    DebugStats stats{};
    const UINT64 count = queue->GetNumStoredMessages();
    for (UINT64 i = 0; i < count; ++i) {
        SIZE_T bytes = 0;
        if (FAILED(queue->GetMessage(i, nullptr, &bytes))) {
            stats.drainFailed = true;
            break;
        }
        std::vector<std::uint8_t> storage(bytes);
        auto* msg = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
        if (FAILED(queue->GetMessage(i, msg, &bytes))) {
            stats.drainFailed = true;
            break;
        }
        ++stats.messages;
        std::printf("debug msg sev=%u id=%u %s\n",
            static_cast<unsigned>(msg->Severity),
            static_cast<unsigned>(msg->ID), msg->pDescription);
        if (msg->Severity <= D3D12_MESSAGE_SEVERITY_WARNING)
            ++stats.faults;
    }
    stats.discarded = queue->GetNumMessagesDiscardedByMessageCountLimit() != 0;
    return stats;
}

int Run(bool wrongBias)
{
    // The sampler is the only thing --wrong-bias touches; every expectation
    // below stays keyed to mip bias -0.5.
    const level_texture::Sampler sampler{ 16, wrongBias ? 0.0f : -0.5f };
    std::printf("sampler aniso=%u mipBias=%.1f%s\n", sampler.anisotropy,
        sampler.mipBias, wrongBias ? " (wrong-bias control)" : "");

    Context ctx;
    CreateContext(ctx);

    // Family A: two epochs through one registry object (begin() resets it).
    r5::native::TextureUpload catalog;
    RunCatalogEpoch(ctx, catalog, 0, sampler);
    RunCatalogEpoch(ctx, catalog, 1, sampler);

    // Family B: compute sampler checks on the same device.
    RunSamplerFamily(ctx, sampler);

    CheckHR(ctx.device->GetDeviceRemovedReason(), "device-ok-after-tests");

    const DebugStats stats = DrainInfo(ctx.info.Get());
    EXPECT(!stats.drainFailed, "info-drain-complete");
    EXPECT(!stats.discarded, "info-no-discarded-messages");
    EXPECT(stats.faults == 0, "info-no-errors-or-warnings");
    std::printf("faults=%u messages=%u discarded=%d\n", stats.faults,
        stats.messages, stats.discarded ? 1 : 0);

    std::printf("RESULT checks=%d fails=%d\n", g_checks, g_fails);
    std::printf("COUNTS uploads=%d epochs=%d samples=%d\n", g_uploads,
        g_epochs, g_samples);
    return g_fails == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char** argv)
{
    bool wrongBias = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--wrong-bias") == 0) {
            wrongBias = true;
        } else {
            std::fprintf(stderr, "usage: texture_test [--wrong-bias]\n");
            return 2;
        }
    }
    try {
        return Run(wrongBias);
    } catch (const EnvironmentFailure& e) {
        std::fprintf(stderr, "ENV: %s\n", e.what());
        return 2;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}