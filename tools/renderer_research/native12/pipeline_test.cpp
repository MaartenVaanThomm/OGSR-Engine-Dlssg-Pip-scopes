// pipeline_test.cpp — standalone D3D12 exercise for r5_native_pipeline.h.
//
// Validates the fixed-root-signature PipelineCache against the real N1 flat
// permutation DXBC (raw deffer_base_flat main_*_5_0 blobs passed on the
// command line, never copied into the repo): debug layer enabled before
// device creation with no suppression, hardware adapter only (no WARP),
// 4 RTVs plus D24S8, independent named expected bindings (VS b0
// dynamic_transforms 464B; PS same b0 plus t0 s_base Texture2D and s0
// smp_base), exact-byte key compares (bytecode copies including a separate
// D3DCompile variant, input-layout values and copied semantic strings,
// blend/raster/depth/sample-mask/format changes), negative bindings on hits
// AND misses, capacity and teardown, plus short deterministic indexed draws
// (fullscreen triangle into a 4x4 offscreen RT, 3 frame slots reused over 6
// frames, serial-dependent constant, real Texture2D SRV and the static point
// sampler) with GPU readback after fences and wrong-constant / wrong-texel
// negative controls. Fails on any InfoQueue warning/error/corruption, on a
// dropped message, or on a missing debug layer. Prints compact counts.
// Exit 0 on pass, 1 on any failure, 2 on usage or fatal I/O error.
//
// Author — Muse Spark (muse-spark-1.3)
//
// Build (compile/link only, outputs in TEMP) from the checkout root:
//   cl /nologo /W4 /WX /DNOMINMAX /std:c++20 /EHsc /Iogsr_engine\Layers\xrRenderDX10
//     tools\renderer_research\native12\pipeline_test.cpp
//     /Fo%TEMP%\r5pipetest\ /Fe%TEMP%\r5pipetest\pipeline_test.exe
//     /link d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib
// Run under the T3 GPU mutex (hardware only, never WARP):
//   pipeline_test.exe <n1-flat.vs.dxbc> <n1-flat.ps.dxbc>

#include "r5_native_arena.h"
#include "r5_native_pipeline.h"
#include "r5_native_resources.h"
#include "r5_native_shader.h"

#include <windows.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace r5n = r5::native;
using r5n::FrameArena;
using r5n::Handle;
using r5n::PipelineCache;
using r5n::Resources;
using r5n::ShaderBinding;
using r5n::ShaderInfo;
using r5n::Table;
using r5n::UploadSlice;

namespace
{

int g_checks = 0;
int g_fails = 0;
int g_draws = 0;
int g_verified = 0;
int g_neg = 0;

#define EXPECT(cond, label)                                             \
    do {                                                                \
        ++g_checks;                                                     \
        if (!(cond)) {                                                  \
            ++g_fails;                                                  \
            std::printf("FAIL %s line=%d\n", label, __LINE__);           \
        }                                                               \
    } while (0)

#define EXPECT_HR(call, want, label)                                    \
    do {                                                                \
        ++g_checks;                                                     \
        const HRESULT hrGot = (call);                                   \
        const HRESULT hrWant = (want);                                  \
        if (hrGot != hrWant) {                                          \
            ++g_fails;                                                  \
            std::printf("FAIL %s line=%d hr=0x%08lX want=0x%08lX\n",    \
                label, __LINE__, static_cast<unsigned long>(hrGot),     \
                static_cast<unsigned long>(hrWant));                    \
        }                                                               \
    } while (0)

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

struct EventHandle {
    HANDLE value = nullptr;
    ~EventHandle()
    {
        if (value != nullptr)
            CloseHandle(value);
    }
    EventHandle(const EventHandle&) = delete;
    EventHandle& operator=(const EventHandle&) = delete;
    EventHandle() = default;
};

std::string NarrowName(const wchar_t* wide)
{
    std::string out;
    for (const wchar_t* p = wide; *p != L'\0'; ++p)
        out.push_back(*p < 128 ? static_cast<char>(*p) : '?');
    return out;
}

// Bounded fence wait: never blocks forever.
HRESULT WaitForValue(ID3D12Fence* fence, UINT64 value, HANDLE event, DWORD timeoutMs)
{
    const UINT64 completed = fence->GetCompletedValue();
    if (completed == UINT64_MAX)
        return DXGI_ERROR_DEVICE_REMOVED;
    if (completed >= value)
        return S_OK;
    HRESULT hr = fence->SetEventOnCompletion(value, event);
    if (FAILED(hr))
        return hr;
    const DWORD wait = WaitForSingleObject(event, timeoutMs);
    if (wait != WAIT_OBJECT_0)
        return HRESULT_FROM_WIN32(WAIT_TIMEOUT);
    const UINT64 after = fence->GetCompletedValue();
    if (after == UINT64_MAX)
        return DXGI_ERROR_DEVICE_REMOVED;
    return after >= value ? S_OK : E_FAIL;
}

struct InfoStats {
    UINT warnings = 0;
    UINT errors = 0;
    bool lost = false;
};

InfoStats DrainInfo(ID3D12InfoQueue* queue)
{
    InfoStats stats{};
    const UINT64 count = queue->GetNumStoredMessagesAllowedByRetrievalFilter();
    for (UINT64 i = 0; i < count; ++i) {
        SIZE_T bytes = 0;
        if (FAILED(queue->GetMessage(i, nullptr, &bytes)))
        {
            stats.lost = true;
            break;
        }
        std::vector<std::uint8_t> storage(bytes);
        auto* msg = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
        if (FAILED(queue->GetMessage(i, msg, &bytes)))
        {
            stats.lost = true;
            break;
        }
        if (msg->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION ||
            msg->Severity == D3D12_MESSAGE_SEVERITY_ERROR)
        {
            ++stats.errors;
            std::fprintf(stderr, "D3D12 error: %s\n", msg->pDescription);
        }
        else if (msg->Severity == D3D12_MESSAGE_SEVERITY_WARNING)
        {
            ++stats.warnings;
            std::fprintf(stderr, "D3D12 warning: %s\n", msg->pDescription);
        }
    }
    if (queue->GetNumMessagesDiscardedByMessageCountLimit() != 0)
        stats.lost = true;
    return stats;
}

std::vector<std::uint8_t> ReadFile(const char* path, const char* label)
{
    FILE* f = nullptr;
    if (fopen_s(&f, path, "rb") != 0 || f == nullptr)
    {
        std::printf("FATAL %s: cannot open input\n", label);
        throw std::runtime_error(label);
    }
    if (std::fseek(f, 0, SEEK_END) != 0)
    {
        std::fclose(f);
        std::printf("FATAL %s: cannot seek input\n", label);
        throw std::runtime_error(label);
    }
    const long size = std::ftell(f);
    if (size <= 0)
    {
        std::fclose(f);
        std::printf("FATAL %s: input is empty or unreadable\n", label);
        throw std::runtime_error(label);
    }
    std::rewind(f);
    std::vector<std::uint8_t> bytes(static_cast<size_t>(size));
    const size_t got = std::fread(bytes.data(), 1, bytes.size(), f);
    std::fclose(f);
    if (got != bytes.size())
    {
        std::printf("FATAL %s: short read\n", label);
        throw std::runtime_error(label);
    }
    return bytes;
}

// Independent named expectations for the flat permutation, taken from the
// fxc disassembly (resource bindings + 464-byte cbuffer spanning offsets
// 0..448): VS exposes only b0, PS exposes the same b0 plus t0/s0.
std::vector<ShaderBinding> VsExpected()
{
    return { { "dynamic_transforms", D3D_SIT_CBUFFER, 0, 1, 0, 464 } };
}

std::vector<ShaderBinding> PsExpected()
{
    return {
        { "dynamic_transforms", D3D_SIT_CBUFFER, 0, 1, 0, 464 },
        { "s_base", D3D_SIT_TEXTURE, 0, 1, D3D_SRV_DIMENSION_TEXTURE2D, 0 },
        { "smp_base", D3D_SIT_SAMPLER, 0, 1, 0, 0 },
    };
}

// Reflection of the on-disk blobs must match the independent expectations
// exactly, including the 464-byte shared cbuffer.
void TestReflection(const std::vector<std::uint8_t>& vs, const std::vector<std::uint8_t>& ps)
{
    ShaderInfo vsInfo{};
    EXPECT_HR(r5n::reflectShader(vs.data(), vs.size(), 1, vsInfo), S_OK, "reflect-vs");
    EXPECT_HR(r5n::validateBindings(vsInfo, VsExpected()), S_OK, "vs-bindings");
    EXPECT(vsInfo.bindings.size() == 1, "vs-one-binding");
    if (vsInfo.bindings.size() == 1)
        EXPECT(vsInfo.bindings[0].bytes == 464, "vs-cbuffer-464");

    ShaderInfo psInfo{};
    EXPECT_HR(r5n::reflectShader(ps.data(), ps.size(), 0, psInfo), S_OK, "reflect-ps");
    EXPECT_HR(r5n::validateBindings(psInfo, PsExpected()), S_OK, "ps-bindings");
    EXPECT(psInfo.bindings.size() == 3, "ps-three-bindings");

    // Swapped stages must fail, not reflect the wrong stage.
    ShaderInfo junk{};
    EXPECT_HR(r5n::reflectShader(vs.data(), vs.size(), 0, junk), E_INVALIDARG, "vs-as-ps-stage");
    EXPECT_HR(r5n::reflectShader(ps.data(), ps.size(), 1, junk), E_INVALIDARG, "ps-as-vs-stage");
}

// Mutable semantic storage owned by the fixture: the cache key must copy the
// strings, so flipping bytes here must flip hit/miss by content, not address.
struct Fixture {
    std::vector<std::uint8_t> vs;
    std::vector<std::uint8_t> ps;
    char semPos[16] = "POSITION";
    char semNormal[16] = "NORMAL";
    char semTangent[16] = "TANGENT";
    char semBinormal[16] = "BINORMAL";
    char semTex[16] = "TEXCOORD";
    D3D12_INPUT_ELEMENT_DESC layout[5] = {};
};

void InitLayout(Fixture& fix)
{
    // slot0 POSITION float3 @0, NORMAL/TANGENT/BINORMAL RGBA8_UNORM
    // @12/16/20, TEXCOORD R16G16_SINT @24 (stride 28), matching the flat VS
    // input signature (POSITION float3, NORMAL/TANGENT/BINORMAL float4,
    // TEXCOORD int2).
    fix.layout[0] = { fix.semPos, 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
        D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 };
    fix.layout[1] = { fix.semNormal, 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
        D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 };
    fix.layout[2] = { fix.semTangent, 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16,
        D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 };
    fix.layout[3] = { fix.semBinormal, 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 20,
        D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 };
    fix.layout[4] = { fix.semTex, 0, DXGI_FORMAT_R16G16_SINT, 0, 24,
        D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 };
}

D3D12_GRAPHICS_PIPELINE_STATE_DESC BaseDesc(ID3D12RootSignature* root, const Fixture& fix,
    const void* vsPtr, SIZE_T vsLen, const void* psPtr, SIZE_T psLen)
{
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = root;
    desc.VS.pShaderBytecode = vsPtr;
    desc.VS.BytecodeLength = vsLen;
    desc.PS.pShaderBytecode = psPtr;
    desc.PS.BytecodeLength = psLen;
    desc.InputLayout.pInputElementDescs = fix.layout;
    desc.InputLayout.NumElements = 5;
    for (UINT i = 0; i < D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
    {
        desc.BlendState.RenderTarget[i].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    }
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.FrontCounterClockwise = FALSE;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.DepthStencilState.DepthEnable = TRUE;
    desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    desc.DepthStencilState.StencilEnable = FALSE;
    desc.DepthStencilState.StencilReadMask = D3D12_DEFAULT_STENCIL_READ_MASK;
    desc.DepthStencilState.StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK;
    desc.DepthStencilState.FrontFace.StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    desc.DepthStencilState.BackFace.StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    desc.SampleMask = UINT_MAX;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
    desc.NumRenderTargets = 4;
    desc.RTVFormats[0] = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.RTVFormats[1] = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.RTVFormats[2] = DXGI_FORMAT_R16G16_FLOAT;
    desc.RTVFormats[3] = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    return desc;
}

// A root signature that is valid on its own but foreign to every
// PipelineCache: empty (no parameters, no samplers) with input-assembler
// input allowed. Never reuse another cache root here: the device interns
// identical serializations, so aux.root() may equal the active root.
Microsoft::WRL::ComPtr<ID3D12RootSignature> MakeForeignRoot(ID3D12Device* device)
{
    D3D12_ROOT_SIGNATURE_DESC rsDesc{};
    rsDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> errors;
    CheckHR(D3D12SerializeRootSignature(&rsDesc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors),
        "foreign-rs-serialize");
    ComPtr<ID3D12RootSignature> foreign;
    CheckHR(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
        IID_PPV_ARGS(&foreign)), "foreign-rs-create");
    return foreign;
}

// Invalid state inputs and unsupported fields: every one must fail before any
// device work, store nothing and leave *borrowed null.
void TestValidation(ID3D12Device* device, Fixture& fix, ID3D12RootSignature* root)
{
    PipelineCache cache;
    CheckHR(cache.init(device, 32), "val-init");
    const std::vector<ShaderBinding> vsExp = VsExpected();
    const std::vector<ShaderBinding> psExp = PsExpected();
    D3D12_GRAPHICS_PIPELINE_STATE_DESC base = BaseDesc(root, fix, fix.vs.data(), fix.vs.size(),
        fix.ps.data(), fix.ps.size());

    EXPECT_HR(cache.get(base, vsExp, psExp, nullptr), E_INVALIDARG, "null-borrowed");

    auto expectInvalid = [&](D3D12_GRAPHICS_PIPELINE_STATE_DESC desc,
        const std::vector<ShaderBinding>& vsB, const std::vector<ShaderBinding>& psB,
        const char* label, HRESULT want = E_INVALIDARG)
    {
        ID3D12PipelineState* out = reinterpret_cast<ID3D12PipelineState*>(1);
        EXPECT_HR(cache.get(desc, vsB, psB, &out), want, label);
        EXPECT(out == nullptr, "invalid-null-out");
        EXPECT(cache.size() == 0, "invalid-no-store");
    };

    D3D12_GRAPHICS_PIPELINE_STATE_DESC bad = base;
    bad.pRootSignature = nullptr;
    expectInvalid(bad, vsExp, psExp, "null-root");
    const ComPtr<ID3D12RootSignature> foreignRoot = MakeForeignRoot(device);
    EXPECT(foreignRoot.Get() != nullptr && foreignRoot.Get() != root, "foreign-root-distinct");
    bad = base;
    bad.pRootSignature = foreignRoot.Get(); // foreign signature
    expectInvalid(bad, vsExp, psExp, "foreign-root");
    bad = base;
    bad.VS.pShaderBytecode = nullptr;
    bad.VS.BytecodeLength = 0;
    expectInvalid(bad, vsExp, psExp, "empty-vs");
    bad = base;
    bad.PS.pShaderBytecode = nullptr;
    bad.PS.BytecodeLength = 0;
    expectInvalid(bad, vsExp, psExp, "empty-ps");
    bad = base; // vertex bytes as pixel shader: stage mismatch
    bad.PS.pShaderBytecode = fix.vs.data();
    bad.PS.BytecodeLength = fix.vs.size();
    expectInvalid(bad, vsExp, psExp, "wrong-stage-ps");
    bad = base; // geometry stage present
    bad.GS.pShaderBytecode = fix.vs.data();
    bad.GS.BytecodeLength = fix.vs.size();
    expectInvalid(bad, vsExp, psExp, "gs-present");
    bad = base; // hull stage present
    bad.HS.pShaderBytecode = fix.vs.data();
    bad.HS.BytecodeLength = fix.vs.size();
    expectInvalid(bad, vsExp, psExp, "hs-present");
    bad = base; // domain stage present
    bad.DS.pShaderBytecode = fix.vs.data();
    bad.DS.BytecodeLength = fix.vs.size();
    expectInvalid(bad, vsExp, psExp, "ds-present");
    bad = base; // stream output
    bad.StreamOutput.NumEntries = 1;
    expectInvalid(bad, vsExp, psExp, "stream-output");
    bad = base; // cached PSO blob
    std::uint8_t blobByte = 0;
    bad.CachedPSO.pCachedBlob = &blobByte;
    bad.CachedPSO.CachedBlobSizeInBytes = 1;
    expectInvalid(bad, vsExp, psExp, "cached-pso");
    bad = base;
    bad.NodeMask = 1;
    expectInvalid(bad, vsExp, psExp, "node-mask");
    bad = base;
    bad.Flags = static_cast<D3D12_PIPELINE_STATE_FLAGS>(1);
    expectInvalid(bad, vsExp, psExp, "non-none-flags");
    bad = base;
    bad.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_UNDEFINED;
    expectInvalid(bad, vsExp, psExp, "undefined-topology");
    bad = base;
    bad.IBStripCutValue = static_cast<D3D12_INDEX_BUFFER_STRIP_CUT_VALUE>(99);
    expectInvalid(bad, vsExp, psExp, "bad-strip-cut");
    bad = base;
    bad.InputLayout.NumElements = D3D12_IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT + 1;
    expectInvalid(bad, vsExp, psExp, "too-many-inputs");
    bad = base;
    bad.InputLayout.pInputElementDescs = nullptr;
    expectInvalid(bad, vsExp, psExp, "null-inputs");
    {
        D3D12_INPUT_ELEMENT_DESC noName[5];
        for (UINT i = 0; i < 5; ++i)
            noName[i] = fix.layout[i];
        noName[0].SemanticName = nullptr;
        bad = base;
        bad.InputLayout.pInputElementDescs = noName;
        expectInvalid(bad, vsExp, psExp, "null-semantic");
    }
    bad = base;
    bad.SampleDesc.Count = 0;
    expectInvalid(bad, vsExp, psExp, "zero-sample-count");
    bad = base;
    bad.NumRenderTargets = D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT + 1;
    expectInvalid(bad, vsExp, psExp, "too-many-rtvs");

    // Corrupt magic: D3DReflect cannot decode it.
    std::vector<std::uint8_t> corrupt = fix.ps;
    corrupt[0] = 'X';
    corrupt[1] = 'Y';
    corrupt[2] = 'Z';
    corrupt[3] = '!';
    bad = base;
    bad.PS.pShaderBytecode = corrupt.data();
    bad.PS.BytecodeLength = corrupt.size();
    {
        ID3D12PipelineState* out = nullptr;
        ++g_checks;
        if (SUCCEEDED(cache.get(bad, vsExp, psExp, &out)))
        {
            ++g_fails;
            std::printf("FAIL corrupt-decode line=%d\n", __LINE__);
        }
        EXPECT(out == nullptr, "corrupt-null-out");
        EXPECT(cache.size() == 0, "corrupt-no-store");
    }

    // Binding mismatches on a MISS: wrong name/size/slot/count/missing/excess.
    std::vector<ShaderBinding> wrong = psExp;
    wrong[1].name = "s_base_typo";
    expectInvalid(base, vsExp, wrong, "miss-wrong-name");
    wrong = psExp;
    wrong[0].bytes = 463;
    expectInvalid(base, vsExp, wrong, "miss-wrong-bytes");
    wrong = psExp;
    wrong[1].slot = 1;
    expectInvalid(base, vsExp, wrong, "miss-wrong-slot");
    wrong = psExp;
    wrong[2].count = 2;
    expectInvalid(base, vsExp, wrong, "miss-wrong-count");
    wrong = psExp;
    wrong[1].dimension = D3D_SRV_DIMENSION_TEXTURE3D;
    expectInvalid(base, vsExp, wrong, "miss-wrong-dimension");
    wrong = psExp;
    wrong.pop_back();
    expectInvalid(base, vsExp, wrong, "miss-missing-entry");
    wrong = psExp;
    wrong.push_back({ "extra", D3D_SIT_SAMPLER, 1, 1, 0, 0 });
    expectInvalid(base, vsExp, wrong, "miss-excess-entry");
    wrong = VsExpected();
    wrong[0].name = "dynamic_transform_typo";
    expectInvalid(base, wrong, psExp, "miss-wrong-vs-name");

    // Null `borrowed` reports E_INVALIDARG first, even before init; a
    // valid out pointer on an uninitialized cache reports E_UNEXPECTED
    // and still leaves *borrowed null.
    PipelineCache fresh;
    EXPECT_HR(fresh.get(base, vsExp, psExp, nullptr), E_INVALIDARG, "get-before-init-null-borrowed");
    {
        ID3D12PipelineState* out = nullptr;
        EXPECT_HR(fresh.get(base, vsExp, psExp, &out), E_UNEXPECTED, "get-before-init");
        EXPECT(out == nullptr, "before-init-null-out");
    }
    EXPECT_HR(fresh.init(nullptr, 4), E_INVALIDARG, "init-null-device");
    EXPECT_HR(fresh.init(device, 0), E_INVALIDARG, "init-zero-capacity");
    CheckHR(fresh.init(device, 4), "fresh-init");
    EXPECT_HR(fresh.init(device, 4), E_UNEXPECTED, "double-init");
}

// Exact key compares: every supported field flips the entry, restoring it
// hits again. Hit bindings are re-validated too.
void TestKeys(Fixture& fix, PipelineCache& cache,
    ID3D12RootSignature* root, ID3D12PipelineState** basePso)
{
    const std::vector<ShaderBinding> vsExp = VsExpected();
    const std::vector<ShaderBinding> psExp = PsExpected();
    D3D12_GRAPHICS_PIPELINE_STATE_DESC base = BaseDesc(root, fix, fix.vs.data(), fix.vs.size(),
        fix.ps.data(), fix.ps.size());

    ID3D12PipelineState* first = nullptr;
    EXPECT_HR(cache.get(base, vsExp, psExp, &first), S_OK, "first-miss");
    EXPECT(first != nullptr, "first-borrowed");
    EXPECT(cache.size() == 1, "size-after-miss");
    EXPECT(cache.hits() == 0, "no-hits-yet");
    *basePso = first;

    ID3D12PipelineState* hit = nullptr;
    EXPECT_HR(cache.get(base, vsExp, psExp, &hit), S_OK, "exact-hit");
    EXPECT(hit == first, "hit-same-pointer");
    EXPECT(cache.hits() == 1, "hit-counted");

    // Negative bindings on a HIT: same key, wrong bindings.
    const UINT64 hitsBefore = cache.hits();
    std::vector<ShaderBinding> wrong = psExp;
    wrong[0].bytes = 480;
    {
        ID3D12PipelineState* out = nullptr;
        EXPECT_HR(cache.get(base, vsExp, wrong, &out), E_INVALIDARG, "hit-wrong-bytes");
        EXPECT(out == nullptr, "hit-wrong-null-out");
    }
    wrong = psExp;
    wrong[1].name = "s_base_typo";
    {
        ID3D12PipelineState* out = nullptr;
        EXPECT_HR(cache.get(base, vsExp, wrong, &out), E_INVALIDARG, "hit-wrong-name");
        EXPECT(out == nullptr, "hit-wrong-name-null");
    }
    wrong = VsExpected();
    wrong[0].slot = 1;
    {
        ID3D12PipelineState* out = nullptr;
        EXPECT_HR(cache.get(base, wrong, psExp, &out), E_INVALIDARG, "hit-wrong-vs-slot");
        EXPECT(out == nullptr, "hit-wrong-vs-null");
    }
    EXPECT(cache.hits() == hitsBefore, "hit-negatives-uncounted");
    EXPECT(cache.size() == 1, "hit-negatives-no-store");

    // Same bytes at a different address still hit: the key copies, it does
    // not compare pointers.
    std::vector<std::uint8_t> vsMoved = fix.vs;
    std::vector<std::uint8_t> psMoved = fix.ps;
    EXPECT(vsMoved.data() != fix.vs.data(), "moved-address-differs");
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC moved = base;
        moved.VS.pShaderBytecode = vsMoved.data();
        moved.PS.pShaderBytecode = psMoved.data();
        ID3D12PipelineState* out = nullptr;
        EXPECT_HR(cache.get(moved, vsExp, psExp, &out), S_OK, "moved-bytes-hit");
        EXPECT(out == first, "moved-same-pso");
    }

    // Two separately compiled constant-color pixel shaders with identical
    // signatures (no inputs, no bindings) and identical descs, differing
    // ONLY in bytecode, must occupy two entries: real compiler output
    // exercises the byte-compare path without ever sending a corrupted blob
    // at the device. The entry points take no inputs so they cannot clash
    // with the real VS output register for SV_Position. Pointer identity
    // is never asserted (the driver may dedupe); size and hit counts prove
    // the key behavior.
    {
        const char* redSrc =
            "float4 main() : SV_Target { return float4(1.0, 0.0, 0.0, 1.0); }";
        const char* greenSrc =
            "float4 main() : SV_Target { return float4(0.0, 1.0, 0.0, 1.0); }";
        ComPtr<ID3DBlob> redBlob;
        ComPtr<ID3DBlob> greenBlob;
        ComPtr<ID3DBlob> compileErrors;
        const HRESULT redHr = D3DCompile(redSrc, std::strlen(redSrc), nullptr, nullptr, nullptr,
            "main", "ps_5_0", 0, 0, &redBlob, &compileErrors);
        if (FAILED(redHr) || !redBlob || redBlob->GetBufferSize() == 0)
        {
            ++g_checks;
            ++g_fails;
            std::printf("FAIL tiny-red-compile line=%d hr=0x%08lX\n", __LINE__,
                static_cast<unsigned long>(redHr));
        }
        const HRESULT greenHr = D3DCompile(greenSrc, std::strlen(greenSrc), nullptr, nullptr,
            nullptr, "main", "ps_5_0", 0, 0, &greenBlob, &compileErrors);
        if (FAILED(greenHr) || !greenBlob || greenBlob->GetBufferSize() == 0)
        {
            ++g_checks;
            ++g_fails;
            std::printf("FAIL tiny-green-compile line=%d hr=0x%08lX\n", __LINE__,
                static_cast<unsigned long>(greenHr));
        }
        if (redBlob && greenBlob && redBlob->GetBufferSize() != 0 &&
            greenBlob->GetBufferSize() != 0)
        {
            EXPECT(redBlob->GetBufferSize() != greenBlob->GetBufferSize() ||
                    std::memcmp(redBlob->GetBufferPointer(), greenBlob->GetBufferPointer(),
                        redBlob->GetBufferSize()) != 0,
                "tiny-blobs-differ");
            D3D12_GRAPHICS_PIPELINE_STATE_DESC descRed = base;
            descRed.PS.pShaderBytecode = redBlob->GetBufferPointer();
            descRed.PS.BytecodeLength = redBlob->GetBufferSize();
            descRed.NumRenderTargets = 1;
            descRed.RTVFormats[1] = DXGI_FORMAT_UNKNOWN;
            descRed.RTVFormats[2] = DXGI_FORMAT_UNKNOWN;
            descRed.RTVFormats[3] = DXGI_FORMAT_UNKNOWN;
            descRed.DepthStencilState.DepthEnable = FALSE;
            descRed.DSVFormat = DXGI_FORMAT_UNKNOWN;
            D3D12_GRAPHICS_PIPELINE_STATE_DESC descGreen = descRed;
            descGreen.PS.pShaderBytecode = greenBlob->GetBufferPointer();
            descGreen.PS.BytecodeLength = greenBlob->GetBufferSize();
            const std::vector<ShaderBinding> empty;
            const UINT sizeBefore = cache.size();
            const UINT64 hitsBeforeTiny = cache.hits();
            ID3D12PipelineState* redPso = nullptr;
            EXPECT_HR(cache.get(descRed, vsExp, empty, &redPso), S_OK, "tiny-red-miss");
            EXPECT(redPso != nullptr, "tiny-red-borrowed");
            ID3D12PipelineState* greenPso = nullptr;
            EXPECT_HR(cache.get(descGreen, vsExp, empty, &greenPso), S_OK, "tiny-green-miss");
            EXPECT(greenPso != nullptr, "tiny-green-borrowed");
            EXPECT(cache.size() == sizeBefore + 2, "tiny-size-grows-two");
            EXPECT(cache.hits() == hitsBeforeTiny, "tiny-misses-uncounted");
            ID3D12PipelineState* redHit = nullptr;
            EXPECT_HR(cache.get(descRed, vsExp, empty, &redHit), S_OK, "tiny-red-hit");
            ID3D12PipelineState* greenHit = nullptr;
            EXPECT_HR(cache.get(descGreen, vsExp, empty, &greenHit), S_OK, "tiny-green-hit");
            EXPECT(cache.hits() == hitsBeforeTiny + 2, "tiny-hits-counted");
            EXPECT(cache.size() == sizeBefore + 2, "tiny-hits-no-store");
        }
    }

    // Semantic strings are copied: a case-only rename still matches the
    // shader input (DX compares semantic names case-insensitively, and the
    // cache compares owned string copies with case-sensitive ==) so the
    // device request stays legal while the key flips hit to miss. A miss
    // never asserts a different PSO pointer (the driver may intern); size
    // and hits prove the new entry.
    {
        const UINT sizeBeforeRename = cache.size();
        const UINT64 hitsBeforeRename = cache.hits();
        fix.semPos[0] = 'p'; // "POSITION" -> "position"
        ID3D12PipelineState* out = nullptr;
        EXPECT_HR(cache.get(base, vsExp, psExp, &out), S_OK, "renamed-misses");
        EXPECT(out != nullptr, "renamed-borrowed");
        EXPECT(cache.size() == sizeBeforeRename + 1, "renamed-size-grows");
        EXPECT(cache.hits() == hitsBeforeRename, "renamed-miss-uncounted");
        fix.semPos[0] = 'P';
        ID3D12PipelineState* restored = nullptr;
        EXPECT_HR(cache.get(base, vsExp, psExp, &restored), S_OK, "renamed-restore-hits");
        EXPECT(restored == first, "renamed-restore-pointer");
        EXPECT(cache.size() == sizeBeforeRename + 1, "renamed-restore-no-store");
        EXPECT(cache.hits() == hitsBeforeRename + 1, "renamed-restore-counted");
    }

    // Every supported field below flips the entry; each block restores the
    // base desc and confirms the original pointer again.
    auto expectMissThenRestore = [&](D3D12_GRAPHICS_PIPELINE_STATE_DESC mut, const char* label)
    {
        const UINT sizeBefore = cache.size();
        const UINT64 hitsBefore = cache.hits();
        ID3D12PipelineState* miss = nullptr;
        char missLabel[128]{};
        std::snprintf(missLabel, sizeof(missLabel), "%.100s-miss", label);
        EXPECT_HR(cache.get(mut, vsExp, psExp, &miss), S_OK, missLabel);
        EXPECT(miss != nullptr, "miss-borrowed");
        EXPECT(cache.size() == sizeBefore + 1, "miss-size-grows");
        EXPECT(cache.hits() == hitsBefore, "miss-hits-uncounted");
        ID3D12PipelineState* back = nullptr;
        char hitLabel[128]{};
        std::snprintf(hitLabel, sizeof(hitLabel), "%.100s-restore", label);
        EXPECT_HR(cache.get(base, vsExp, psExp, &back), S_OK, hitLabel);
        EXPECT(back == first, "restore-pointer");
    };

    {
        D3D12_INPUT_ELEMENT_DESC alt[5];
        for (UINT i = 0; i < 5; ++i)
            alt[i] = fix.layout[i];
        alt[4].Format = DXGI_FORMAT_R32G32_SINT; // TEXCOORD format flip
        D3D12_GRAPHICS_PIPELINE_STATE_DESC mut = base;
        mut.InputLayout.pInputElementDescs = alt;
        expectMissThenRestore(mut, "input-format");
        alt[4] = fix.layout[4];
        alt[1].AlignedByteOffset = 28; // NORMAL offset flip (aligned)
        mut.InputLayout.pInputElementDescs = alt;
        expectMissThenRestore(mut, "input-offset");
        alt[1] = fix.layout[1];
        alt[2].InputSlot = 1; // TANGENT slot flip
        mut.InputLayout.pInputElementDescs = alt;
        expectMissThenRestore(mut, "input-slot");
    }
    {
        // Index variation via an extra unused element: retargeting a
        // consumed POSITION0 to index 1 would leave the shader input
        // unmatched, so a sixth element (TEXCOORD1) extends the key while
        // every shader input stays matched and the layout stays legal.
        D3D12_INPUT_ELEMENT_DESC alt[6];
        for (UINT i = 0; i < 5; ++i)
            alt[i] = fix.layout[i];
        alt[5] = { fix.semTex, 1, DXGI_FORMAT_R32_FLOAT, 0, 28,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 };
        D3D12_GRAPHICS_PIPELINE_STATE_DESC mut = base;
        mut.InputLayout.pInputElementDescs = alt;
        mut.InputLayout.NumElements = 6;
        expectMissThenRestore(mut, "input-extra");
    }
    {
        // Fully specified alpha blend: every factor valid, so the miss is a
        // key difference and the device request itself stays legal.
        D3D12_GRAPHICS_PIPELINE_STATE_DESC mut = base;
        mut.BlendState.RenderTarget[0].BlendEnable = TRUE;
        mut.BlendState.RenderTarget[0].LogicOpEnable = FALSE;
        mut.BlendState.RenderTarget[0].SrcBlend = D3D12_BLEND_SRC_ALPHA;
        mut.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
        mut.BlendState.RenderTarget[0].BlendOp = D3D12_BLEND_OP_ADD;
        mut.BlendState.RenderTarget[0].SrcBlendAlpha = D3D12_BLEND_ONE;
        mut.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ZERO;
        mut.BlendState.RenderTarget[0].BlendOpAlpha = D3D12_BLEND_OP_ADD;
        mut.BlendState.RenderTarget[0].LogicOp = D3D12_LOGIC_OP_NOOP;
        expectMissThenRestore(mut, "blend");
    }
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC mut = base;
        mut.RasterizerState.CullMode = D3D12_CULL_MODE_FRONT;
        expectMissThenRestore(mut, "raster");
    }
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC mut = base;
        mut.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_GREATER;
        expectMissThenRestore(mut, "depth");
    }
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC mut = base;
        mut.SampleMask = 0x0F0F0F0F;
        expectMissThenRestore(mut, "sample-mask");
    }
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC mut = base;
        mut.RTVFormats[1] = DXGI_FORMAT_R16G16B16A16_FLOAT;
        expectMissThenRestore(mut, "rtv-format");
    }
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC mut = base;
        mut.DSVFormat = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
        expectMissThenRestore(mut, "dsv-format");
    }
}

// A full cache reports E_OUTOFMEMORY with no eviction and keeps its entry.
void TestCapacity(ID3D12Device* device, Fixture& fix, ID3D12RootSignature* root)
{
    // NOTE: `small` is a char macro from the RPC headers: never use it as an
    // identifier under <windows.h>.
    PipelineCache probe;
    CheckHR(probe.init(device, 1), "cap-init");
    const std::vector<ShaderBinding> vsExp = VsExpected();
    const std::vector<ShaderBinding> psExp = PsExpected();
    D3D12_GRAPHICS_PIPELINE_STATE_DESC base = BaseDesc(root, fix, fix.vs.data(), fix.vs.size(),
        fix.ps.data(), fix.ps.size());
    ID3D12PipelineState* first = nullptr;
    EXPECT_HR(probe.get(base, vsExp, psExp, &first), S_OK, "cap-first-miss");
    EXPECT(probe.size() == 1, "cap-size");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC mut = base;
    mut.SampleMask = 0x00FF00FF;
    ID3D12PipelineState* out = nullptr;
    EXPECT_HR(probe.get(mut, vsExp, psExp, &out), E_OUTOFMEMORY, "cap-full");
    EXPECT(out == nullptr, "cap-full-null-out");
    EXPECT(probe.size() == 1, "cap-no-eviction");
    ID3D12PipelineState* hit = nullptr;
    EXPECT_HR(probe.get(base, vsExp, psExp, &hit), S_OK, "cap-hit-after-full");
    EXPECT(hit == first, "cap-hit-pointer");
}

// ---------------------------------------------------------------------------
// Small deterministic draws through the cached PSO: fullscreen triangle,
// 4x4 offscreen RT, 3 frame slots reused over 6 frames, serial-dependent
// constant, real Texture2D SRV and the static point sampler. Readback is
// verified only after the slot fence retires.
//
// Pixel truth (from the flat disassembly): the PS returns the point-sampled
// texel in o1.xyz with o1.w = 0.007843 (RTV1 alpha byte 2), and gates RTV3
// on L_hotness.x: o3.xy holds L_hotness.xy when L_hotness.x > 0, otherwise
// o3 is all zero. RTV0/RTV2 carry derived deferred data and are not
// asserted.
inline constexpr UINT kRTSize = 4;
inline constexpr UINT kFrames = 6;
inline constexpr UINT kSlots = 3;
inline constexpr UINT64 kReadbackPitch = 256;
inline constexpr UINT64 kReadbackBytes = kReadbackPitch * kRTSize;

struct Vertex {
    float px, py, pz;
    std::uint8_t n[4];
    std::uint8_t t[4];
    std::uint8_t b[4];
    std::int16_t tu, tv;
};
static_assert(sizeof(Vertex) == 28, "flat vertex stride is 28 bytes");

void FillConstants(float* rows /*29x4*/, float hx, float hy)
{
    for (UINT i = 0; i < 29 * 4; ++i)
        rows[i] = 0.0f;
    rows[0 * 4 + 0] = 1.0f; // m_WVP identity
    rows[1 * 4 + 1] = 1.0f;
    rows[2 * 4 + 2] = 1.0f;
    rows[3 * 4 + 3] = 1.0f;
    rows[4 * 4 + 0] = 1.0f; // m_WV identity 3x4
    rows[5 * 4 + 1] = 1.0f;
    rows[6 * 4 + 2] = 1.0f;
    rows[13 * 4 + 0] = 1.0f; // m_WVP_old identity
    rows[14 * 4 + 1] = 1.0f;
    rows[15 * 4 + 2] = 1.0f;
    rows[16 * 4 + 3] = 1.0f;
    rows[28 * 4 + 0] = hx; // L_hotness
    rows[28 * 4 + 1] = hy;
}

struct SlotIO {
    FrameArena arena;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Resource> rb1; // RTV1 readback
    ComPtr<ID3D12Resource> rb3; // RTV3 readback
    UINT64 fence = 0;
    UINT serial = 0;
};

ComPtr<ID3D12Resource> MakeReadback(ID3D12Device* device, const char* label)
{
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = kReadbackBytes;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_UNKNOWN;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> rb;
    CheckHR(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
        D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&rb)), label);
    return rb;
}

void Barrier(ID3D12GraphicsCommandList* list, ID3D12Resource* res,
    D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition.pResource = res;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = before;
    b.Transition.StateAfter = after;
    list->ResourceBarrier(1, &b);
}

// Reads every 4x4 pixel from a readback buffer and compares against RGBA8
// `want`. Returns false on any mismatch.
bool CheckPixels(ID3D12Resource* rb, const std::uint8_t want[4], const char* label)
{
    void* mapped = nullptr;
    const D3D12_RANGE read{ 0, kReadbackBytes };
    if (FAILED(rb->Map(0, &read, &mapped)))
    {
        ++g_checks;
        ++g_fails;
        std::printf("FAIL %s-map line=%d\n", label, __LINE__);
        return false;
    }
    bool ok = true;
    const auto* base = static_cast<const std::uint8_t*>(mapped);
    for (UINT y = 0; y < kRTSize && ok; ++y)
        for (UINT x = 0; x < kRTSize && ok; ++x)
        {
            const std::uint8_t* px = base + static_cast<size_t>(y) * kReadbackPitch +
                static_cast<size_t>(x) * 4;
            if (std::memcmp(px, want, 4) != 0)
                ok = false;
        }
    const D3D12_RANGE noWrite{ 0, 0 };
    rb->Unmap(0, &noWrite);
    ++g_checks;
    if (!ok)
    {
        ++g_fails;
        std::printf("FAIL %s line=%d\n", label, __LINE__);
    }
    return ok;
}

void RunDraws(ID3D12Device* device, ID3D12PipelineState* pso, ID3D12RootSignature* root)
{
    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ComPtr<ID3D12CommandQueue> queue;
    CheckHR(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue)), "draw-queue");
    ComPtr<ID3D12Fence> fence;
    CheckHR(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "draw-fence");
    EventHandle event;
    event.value = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (event.value == nullptr)
        Fatal("draw-event", E_FAIL);
    UINT64 nextFence = 1;
    auto waitFor = [&](UINT64 value, const char* op)
    {
        CheckHR(WaitForValue(fence.Get(), value, event.value, 10000), op);
        CheckHR(device->GetDeviceRemovedReason(), "draw-device-ok");
    };

    // 4 RTVs + depth, created directly in their steady states.
    D3D12_DESCRIPTOR_HEAP_DESC rtvHeapDesc{};
    rtvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvHeapDesc.NumDescriptors = 4;
    ComPtr<ID3D12DescriptorHeap> rtvHeap;
    CheckHR(device->CreateDescriptorHeap(&rtvHeapDesc, IID_PPV_ARGS(&rtvHeap)), "rtv-heap");
    D3D12_DESCRIPTOR_HEAP_DESC dsvHeapDesc{};
    dsvHeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
    dsvHeapDesc.NumDescriptors = 1;
    ComPtr<ID3D12DescriptorHeap> dsvHeap;
    CheckHR(device->CreateDescriptorHeap(&dsvHeapDesc, IID_PPV_ARGS(&dsvHeap)), "dsv-heap");
    const UINT rtvStride = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    const DXGI_FORMAT rtFormats[4] = { DXGI_FORMAT_R16G16B16A16_FLOAT,
        DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R8G8B8A8_UNORM };
    ComPtr<ID3D12Resource> rt[4];
    D3D12_CPU_DESCRIPTOR_HANDLE rtv[4]{};
    for (UINT i = 0; i < 4; ++i)
    {
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = kRTSize;
        desc.Height = kRTSize;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = rtFormats[i];
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        const FLOAT clearColor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        D3D12_CLEAR_VALUE clear{};
        clear.Format = rtFormats[i];
        std::memcpy(clear.Color, clearColor, sizeof(clearColor));
        CheckHR(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_RENDER_TARGET, &clear, IID_PPV_ARGS(&rt[i])), "draw-rt");
        rtv[i] = rtvHeap->GetCPUDescriptorHandleForHeapStart();
        rtv[i].ptr += static_cast<SIZE_T>(i) * rtvStride;
        device->CreateRenderTargetView(rt[i].Get(), nullptr, rtv[i]);
    }
    ComPtr<ID3D12Resource> depth;
    D3D12_CPU_DESCRIPTOR_HANDLE dsv = dsvHeap->GetCPUDescriptorHandleForHeapStart();
    {
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = kRTSize;
        desc.Height = kRTSize;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_CLEAR_VALUE clear{};
        clear.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
        clear.DepthStencil.Depth = 1.0f;
        CheckHR(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
            D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear, IID_PPV_ARGS(&depth)), "draw-depth");
        device->CreateDepthStencilView(depth.Get(), nullptr, dsv);
    }

    // Readback footprint for a 4x4 RGBA8 target: padded 256-byte rows.
    {
        D3D12_RESOURCE_DESC probe{};
        probe.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        probe.Width = kRTSize;
        probe.Height = kRTSize;
        probe.DepthOrArraySize = 1;
        probe.MipLevels = 1;
        probe.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        probe.SampleDesc.Count = 1;
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
        UINT rows = 0;
        UINT64 rowBytes = 0;
        UINT64 total = 0;
        device->GetCopyableFootprints(&probe, 0, 1, 0, &layout, &rows, &rowBytes, &total);
        // pRowSizeInBytes is UNPADDED (4x4 RGBA8 = 16); the padded stride
        // lives in Footprint.RowPitch (256). Total is NumRows - 1 full
        // pitches plus one unpadded row: 3 * 256 + 16 = 784, which must fit
        // the 1024-byte buffer.
        const UINT64 kRowBytes = static_cast<UINT64>(kRTSize) * 4;
        EXPECT(rowBytes == kRowBytes, "readback-row-bytes");
        EXPECT(layout.Footprint.RowPitch == kReadbackPitch && rows == kRTSize, "readback-layout");
        EXPECT(total >= (static_cast<UINT64>(kRTSize) - 1) * layout.Footprint.RowPitch + kRowBytes &&
                total <= kReadbackBytes,
            "readback-total-fits");
    }

    // Shared geometry + positive texture uploaded once through the registry.
    Resources res;
    CheckHR(res.init(device, 16), "draw-res-init");
    FrameArena initArena;
    CheckHR(initArena.init(device, 65536, 4), "draw-init-arena");
    CheckHR(initArena.begin(0), "draw-init-begin");
    ComPtr<ID3D12CommandAllocator> initAlloc;
    CheckHR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
        IID_PPV_ARGS(&initAlloc)), "draw-init-alloc");
    ComPtr<ID3D12GraphicsCommandList> initList;
    CheckHR(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, initAlloc.Get(), nullptr,
        IID_PPV_ARGS(&initList)), "draw-init-list");

    Vertex verts[3]{};
    verts[0].px = -1.0f; verts[0].py = -1.0f; verts[0].pz = 0.5f;
    verts[1].px = 3.0f; verts[1].py = -1.0f; verts[1].pz = 0.5f;
    verts[2].px = -1.0f; verts[2].py = 3.0f; verts[2].pz = 0.5f;
    for (UINT i = 0; i < 3; ++i)
    {
        verts[i].n[0] = 128; verts[i].n[1] = 128; verts[i].n[2] = 255; verts[i].n[3] = 255;
        verts[i].t[0] = 255; verts[i].t[1] = 255; verts[i].t[2] = 255; verts[i].t[3] = 255;
        verts[i].b[0] = 255; verts[i].b[1] = 255; verts[i].b[2] = 255; verts[i].b[3] = 255;
        verts[i].tu = 512; verts[i].tv = 512; // UV 0.5 after the 1/1024 scale
    }
    const std::uint32_t indices[3] = { 0, 1, 2 };
    static constexpr std::uint8_t texelPos[4] = { 0x11, 0x22, 0x33, 0xFF };
    static constexpr std::uint8_t texelNeg[4] = { 0xAA, 0xBB, 0xCC, 0xFF };

    Handle hVb{}, hIb{}, hTexPos{};
    CheckHR(res.buffer(initList.Get(), initArena, verts, sizeof(verts),
        D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER, hVb), "draw-vb");
    CheckHR(res.buffer(initList.Get(), initArena, indices, sizeof(indices),
        D3D12_RESOURCE_STATE_INDEX_BUFFER, hIb), "draw-ib");
    CheckHR(res.rgba8(initList.Get(), initArena, texelPos, 1, 1, 4,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, hTexPos), "draw-tex");
    CheckHR(initArena.seal(nextFence), "draw-init-seal");
    CheckHR(initList->Close(), "draw-init-close");
    ID3D12CommandList* initSubmit[1] = { initList.Get() };
    queue->ExecuteCommandLists(1, initSubmit);
    res.submitted();
    CheckHR(queue->Signal(fence.Get(), nextFence), "draw-init-signal");
    waitFor(nextFence, "draw-init-drain");
    CheckHR(res.collect(nextFence), "draw-init-collect");
    ++nextFence;

    ID3D12Resource* vbRes = nullptr;
    ID3D12Resource* ibRes = nullptr;
    ID3D12Resource* texPosRes = nullptr;
    CheckHR(res.get(hVb, &vbRes), "draw-get-vb");
    CheckHR(res.get(hIb, &ibRes), "draw-get-ib");
    CheckHR(res.get(hTexPos, &texPosRes), "draw-get-tex");
    D3D12_VERTEX_BUFFER_VIEW vbv{};
    vbv.BufferLocation = vbRes->GetGPUVirtualAddress();
    vbv.SizeInBytes = static_cast<UINT>(sizeof(verts));
    vbv.StrideInBytes = sizeof(Vertex);
    D3D12_INDEX_BUFFER_VIEW ibv{};
    ibv.BufferLocation = ibRes->GetGPUVirtualAddress();
    ibv.SizeInBytes = static_cast<UINT>(sizeof(indices));
    ibv.Format = DXGI_FORMAT_R32_UINT;

    SlotIO slots[kSlots];
    for (UINT s = 0; s < kSlots; ++s)
    {
        CheckHR(slots[s].arena.init(device, 65536, 4), "draw-slot-arena");
        CheckHR(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
            IID_PPV_ARGS(&slots[s].alloc)), "draw-slot-alloc");
        CheckHR(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
            slots[s].alloc.Get(), nullptr, IID_PPV_ARGS(&slots[s].list)), "draw-slot-list");
        CheckHR(slots[s].list->Close(), "draw-slot-preclose");
        slots[s].rb1 = MakeReadback(device, "draw-rb1");
        slots[s].rb3 = MakeReadback(device, "draw-rb3");
    }

    D3D12_VIEWPORT vp{ 0.0f, 0.0f, static_cast<FLOAT>(kRTSize), static_cast<FLOAT>(kRTSize),
        0.0f, 1.0f };
    D3D12_RECT sc{ 0, 0, static_cast<LONG>(kRTSize), static_cast<LONG>(kRTSize) };
    const FLOAT clearRgba[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

    auto verifyPositive = [&](UINT slot, UINT serial, const char* label)
    {
        // o1.xyz is the point-sampled texel; o1.w is the shader literal
        // 0.007843, which quantizes to round(255 * 0.007843) = 2.
        const std::uint8_t want1[4] = { static_cast<std::uint8_t>(texelPos[0]),
            static_cast<std::uint8_t>(texelPos[1]), static_cast<std::uint8_t>(texelPos[2]), 2 };
        const bool ok1 = CheckPixels(slots[slot].rb1.Get(), want1, label);
        const float hy = (serial % 2 == 0) ? 0.0f : 1.0f;
        const std::uint8_t yByte = hy > 0.5f ? 255 : 0;
        const std::uint8_t want3[4] = { 255, yByte, 0, 255 };
        const bool ok3 = CheckPixels(slots[slot].rb3.Get(), want3, label);
        if (ok1 && ok3)
            ++g_verified;
    };

    auto recordDraw = [&](UINT slot, UINT serial, ID3D12Resource* tex, float hx, float hy)
    {
        SlotIO& io = slots[slot];
        CheckHR(io.arena.begin(fence->GetCompletedValue()), "draw-begin");
        float rows[29 * 4];
        FillConstants(rows, hx, hy);
        UploadSlice slice{};
        CheckHR(io.arena.constants(rows, 464, slice), "draw-constants");
        Table tab{};
        CheckHR(io.arena.table(1, tab), "draw-table");
        device->CreateShaderResourceView(tex, nullptr, tab.cpu);

        CheckHR(io.alloc->Reset(), "draw-alloc-reset");
        CheckHR(io.list->Reset(io.alloc.Get(), pso), "draw-list-reset");
        ID3D12DescriptorHeap* heaps[1] = { tab.heap };
        io.list->SetDescriptorHeaps(1, heaps);
        io.list->OMSetRenderTargets(4, rtv, FALSE, &dsv);
        for (UINT i = 0; i < 4; ++i)
            io.list->ClearRenderTargetView(rtv[i], clearRgba, 0, nullptr);
        io.list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
        io.list->RSSetViewports(1, &vp);
        io.list->RSSetScissorRects(1, &sc);
        io.list->SetGraphicsRootSignature(root);
        io.list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        io.list->IASetVertexBuffers(0, 1, &vbv);
        io.list->IASetIndexBuffer(&ibv);
        io.list->SetGraphicsRootConstantBufferView(0, slice.gpu);
        io.list->SetGraphicsRootDescriptorTable(1, tab.gpu);
        io.list->DrawIndexedInstanced(3, 1, 0, 0, 0);
        Barrier(io.list.Get(), rt[1].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_COPY_SOURCE);
        Barrier(io.list.Get(), rt[3].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION dst1{};
        dst1.pResource = io.rb1.Get();
        dst1.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst1.PlacedFootprint.Offset = 0;
        dst1.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        dst1.PlacedFootprint.Footprint.Width = kRTSize;
        dst1.PlacedFootprint.Footprint.Height = kRTSize;
        dst1.PlacedFootprint.Footprint.Depth = 1;
        dst1.PlacedFootprint.Footprint.RowPitch =
            static_cast<UINT>(kReadbackPitch);
        D3D12_TEXTURE_COPY_LOCATION src1{};
        src1.pResource = rt[1].Get();
        src1.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        io.list->CopyTextureRegion(&dst1, 0, 0, 0, &src1, nullptr);
        D3D12_TEXTURE_COPY_LOCATION dst3 = dst1;
        dst3.pResource = io.rb3.Get();
        D3D12_TEXTURE_COPY_LOCATION src3 = src1;
        src3.pResource = rt[3].Get();
        io.list->CopyTextureRegion(&dst3, 0, 0, 0, &src3, nullptr);
        Barrier(io.list.Get(), rt[1].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
            D3D12_RESOURCE_STATE_RENDER_TARGET);
        Barrier(io.list.Get(), rt[3].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
            D3D12_RESOURCE_STATE_RENDER_TARGET);
        CheckHR(io.list->Close(), "draw-close");
        ID3D12CommandList* submit[1] = { io.list.Get() };
        queue->ExecuteCommandLists(1, submit);
        CheckHR(queue->Signal(fence.Get(), nextFence), "draw-signal");
        io.fence = nextFence;
        io.serial = serial;
        CheckHR(io.arena.seal(nextFence), "draw-seal");
        ++nextFence;
        ++g_draws;
    };

    // 6 frames over 3 slots: every slot is verified after its fence retires
    // and then reused, so each slot proves retire-then-reuse once.
    for (UINT f = 0; f < kFrames; ++f)
    {
        const UINT slot = f % kSlots;
        if (f >= kSlots)
        {
            waitFor(slots[slot].fence, "draw-reuse-wait");
            char label[64]{};
            std::snprintf(label, sizeof(label), "frame-%u-rbv", slots[slot].serial);
            verifyPositive(slot, slots[slot].serial, label);
        }
        const UINT serial = f + 1;
        const float hy = (serial % 2 == 0) ? 0.0f : 1.0f;
        recordDraw(slot, serial, texPosRes, 1.0f, hy);
    }
    for (UINT s = 0; s < kSlots; ++s)
    {
        waitFor(slots[s].fence, "draw-tail-wait");
        char label[64]{};
        std::snprintf(label, sizeof(label), "frame-%u-rbv", slots[s].serial);
        verifyPositive(s, slots[s].serial, label);
    }

    // Negative control 1 (wrong constant): L_hotness.x = 0 gates RTV3 to
    // zero. The draw must differ from the positive expectation.
    {
        waitFor(slots[0].fence, "negA-wait");
        recordDraw(0, kFrames + 1, texPosRes, 0.0f, 1.0f);
        waitFor(slots[0].fence, "negA-drain");
        const std::uint8_t zero[4] = { 0, 0, 0, 0 };
        const std::uint8_t positive[4] = { 255, 255, 0, 255 };
        const bool isZero = CheckPixels(slots[0].rb3.Get(), zero, "negA-zero");
        void* mapped = nullptr;
        const D3D12_RANGE read{ 0, kReadbackBytes };
        if (SUCCEEDED(slots[0].rb3.Get()->Map(0, &read, &mapped)))
        {
            ++g_checks;
            if (std::memcmp(mapped, positive, 4) == 0)
            {
                ++g_fails;
                std::printf("FAIL negA-differs line=%d\n", __LINE__);
            }
            const D3D12_RANGE noWrite{ 0, 0 };
            slots[0].rb3.Get()->Unmap(0, &noWrite);
        }
        else
        {
            ++g_checks;
            ++g_fails;
            std::printf("FAIL negA-remap line=%d\n", __LINE__);
        }
        if (isZero)
            ++g_neg;
    }

    // Negative control 2 (wrong texture): a one-texel swap must move RTV1.
    {
        CheckHR(initArena.begin(fence->GetCompletedValue()), "negB-arena-begin");
        CheckHR(initAlloc->Reset(), "negB-alloc-reset");
        CheckHR(initList->Reset(initAlloc.Get(), nullptr), "negB-list-reset");
        Handle hTexNeg{};
        CheckHR(res.rgba8(initList.Get(), initArena, texelNeg, 1, 1, 4,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, hTexNeg), "negB-tex");
        CheckHR(initList->Close(), "negB-close");
        ID3D12CommandList* submit[1] = { initList.Get() };
        queue->ExecuteCommandLists(1, submit);
        res.submitted();
        CheckHR(queue->Signal(fence.Get(), nextFence), "negB-signal");
        waitFor(nextFence, "negB-upload-drain");
        ++nextFence;
        ID3D12Resource* texNegRes = nullptr;
        CheckHR(res.get(hTexNeg, &texNegRes), "negB-get-tex");
        waitFor(slots[1].fence, "negB-wait");
        recordDraw(1, kFrames + 2, texNegRes, 1.0f, 1.0f);
        waitFor(slots[1].fence, "negB-drain");
        const std::uint8_t wantNeg[4] = { static_cast<std::uint8_t>(texelNeg[0]),
            static_cast<std::uint8_t>(texelNeg[1]), static_cast<std::uint8_t>(texelNeg[2]), 2 };
        CheckPixels(slots[1].rb1.Get(), wantNeg, "negB-texel");
        ++g_checks;
        if (wantNeg[0] == texelPos[0] && wantNeg[1] == texelPos[1] && wantNeg[2] == texelPos[2])
        {
            ++g_fails;
            std::printf("FAIL negB-fixture line=%d\n", __LINE__);
        }
        ++g_neg;
        CheckHR(res.retire(hTexNeg, nextFence - 1), "negB-retire");
    }

    // GPU idle before teardown: every fence retired, device healthy.
    waitFor(nextFence - 1, "draw-final-idle");
    CheckHR(res.collect(nextFence - 1), "draw-collect");
    CheckHR(res.clearIdle(), "draw-clear-idle");
    for (UINT s = 0; s < kSlots; ++s)
        slots[s].arena.reset();
    initArena.reset();
    res.reset();
}

// After GPU idle: reset() zeroes size/hits, keeps the root, and the cache
// accepts a fresh miss for the same key.
void TestReset(PipelineCache& cache, Fixture& fix, ID3D12RootSignature* root,
    const std::vector<ShaderBinding>& vsExp, const std::vector<ShaderBinding>& psExp)
{
    ID3D12RootSignature* kept = cache.root();
    EXPECT(kept != nullptr, "reset-root-kept");
    const UINT sizeBefore = cache.size();
    const UINT64 hitsBefore = cache.hits();
    EXPECT(sizeBefore > 0 && hitsBefore > 0, "reset-had-state");
    cache.reset();
    EXPECT(cache.size() == 0, "reset-size-zero");
    EXPECT(cache.hits() == 0, "reset-hits-zero");
    EXPECT(cache.root() == kept, "reset-root-same");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC base = BaseDesc(root, fix, fix.vs.data(), fix.vs.size(),
        fix.ps.data(), fix.ps.size());
    ID3D12PipelineState* fresh = nullptr;
    EXPECT_HR(cache.get(base, vsExp, psExp, &fresh), S_OK, "reset-remiss");
    EXPECT(fresh != nullptr, "reset-remiss-borrowed");
    EXPECT(cache.size() == 1, "reset-size-one");
}

int Run(const std::vector<std::uint8_t>& vs, const std::vector<std::uint8_t>& ps)
{
    ComPtr<ID3D12Debug> debug;
    if (FAILED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))) || !debug)
        Fatal("debug-layer-missing", E_FAIL);
    debug->EnableDebugLayer();

    ComPtr<IDXGIFactory4> factory;
    CheckHR(CreateDXGIFactory2(DXGI_CREATE_FACTORY_DEBUG, IID_PPV_ARGS(&factory)), "factory");

    // Hardware only: software adapters are skipped, WARP is never selected.
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; ; ++i)
    {
        ComPtr<IDXGIAdapter1> candidate;
        if (factory->EnumAdapters1(i, &candidate) == DXGI_ERROR_NOT_FOUND)
            break;
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(candidate->GetDesc1(&desc)))
            continue;
        if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0)
            continue;
        if (FAILED(D3D12CreateDevice(candidate.Get(), D3D_FEATURE_LEVEL_11_0,
            __uuidof(ID3D12Device), nullptr)))
            continue;
        adapter = candidate;
        break;
    }
    if (adapter.Get() == nullptr)
        Fatal("no-hardware-adapter", E_FAIL);
    DXGI_ADAPTER_DESC1 desc{};
    CheckHR(adapter->GetDesc1(&desc), "adapter-desc");
    std::printf("ADAPTER name=%s hardware=1\n", NarrowName(desc.Description).c_str());

    ComPtr<ID3D12Device> device;
    CheckHR(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)),
        "device");
    ComPtr<ID3D12InfoQueue> info;
    if (FAILED(device.As(&info)) || !info)
        Fatal("info-queue-missing-debug", E_FAIL);
    // No suppression: the retrieval filter is untouched and stored messages
    // are never cleared, so DrainInfo sees everything from device creation
    // on and fails on warnings/errors and on drops.
    CheckHR(info->SetMessageCountLimit(4096), "info-limit");

    Fixture fix;
    fix.vs = vs;
    fix.ps = ps;
    InitLayout(fix);

    TestReflection(fix.vs, fix.ps);

    PipelineCache cache;
    CheckHR(cache.init(device.Get(), 32), "cache-init");
    TestValidation(device.Get(), fix, cache.root());

    ID3D12PipelineState* pso = nullptr;
    const std::vector<ShaderBinding> vsExp = VsExpected();
    const std::vector<ShaderBinding> psExp = PsExpected();
    TestKeys(fix, cache, cache.root(), &pso);
    TestCapacity(device.Get(), fix, cache.root());

    RunDraws(device.Get(), pso, cache.root());
    TestReset(cache, fix, cache.root(), vsExp, psExp);

    const InfoStats stats = DrainInfo(info.Get());
    EXPECT(!stats.lost, "info-no-lost-messages");
    EXPECT(stats.errors == 0, "info-no-errors");
    EXPECT(stats.warnings == 0, "info-no-warnings");

    std::printf("RESULT checks=%d fails=%d\n", g_checks, g_fails);
    std::printf("COUNTS draws=%d verified=%d neg=%d size=%u hits=%llu\n", g_draws, g_verified,
        g_neg, cache.size(), static_cast<unsigned long long>(cache.hits()));
    return g_fails == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 3)
    {
        std::fprintf(stderr, "usage: pipeline_test <n1-flat.vs.dxbc> <n1-flat.ps.dxbc>\n");
        return 2;
    }
    std::vector<std::uint8_t> vs;
    std::vector<std::uint8_t> ps;
    try
    {
        vs = ReadFile(argv[1], "vs-input");
        ps = ReadFile(argv[2], "ps-input");
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 2;
    }
    try
    {
        return Run(vs, ps);
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}


