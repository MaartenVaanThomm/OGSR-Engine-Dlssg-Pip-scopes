// visibility12: hardware D3D12 compute frustum culler plus GPU-driven
// diagnostic draws for Phase 4 static visibility research
// (Windows x64, C++17).
//
// Usage: visibility12 geometry.bin cull.hlsl indirect.hlsl [--omit]
//
// geometry.bin is the versioned GPU input described in
// tools/renderer_research/overlap/CANDIDATES.md: ASCII magic "R5VS",
// uint32 version 1, frame, and leaf count, then PiP view, PiP projection,
// main view, and main projection (each 16 row-major binary32 values), then
// one tightly packed 28-byte row per leaf (uint32 ID + six binary32 bounds
// in min-XYZ then max-XYZ order). See geometry.h for the decoded form.
// matrices[] follows the blob order: [0] PiP view, [1] PiP projection,
// [2] main view, [3] main projection.
//
// The program compiles cull.hlsl (entry CSMain, profile cs_5_0) and runs one
// thread per leaf over both cameras, exactly like visibility11. The GPU
// generates every output ID and both mask bits: the output buffer is
// pre-filled with a 0xFFFFFFFF sentinel per word, never with expected bits,
// and any entry the shader did not overwrite fails the run. Stdout starts
// with the ASCII mask consumed by tools/renderer_research/overlap/
// compute.py: a header line "R5MASK 1 <frame> <count>" followed by one
// "<id> <pip 0/1> <main 0/1>" line per leaf in input order, then two BIN
// lines per group in the same order and format as visibility11.
//
// A second compute kernel (indirect.hlsl, entry CSMain, profile cs_5_0)
// transforms each 65-word bin into 64 D3D12_DRAW_INDEXED_ARGUMENTS entries
// plus one uint count. The host then issues one ExecuteIndirect per bin,
// including zero-count bins, against an R32_UINT diagnostic image. Each
// positive slot draws one indexed triangle that writes its exact leaf ID
// into a unique pixel selected by bin and rank (x = rank, y = flat bin
// index), so active pixels must equal the BIN ID lists and every inactive
// pixel must stay zero. After the BIN lines the program emits one PIX line
// per bin in the same order: "PIX <group> <pip|main> <count>
// <space-separated actual pixel IDs for active slots>".
//
// The host reads back and checks every argument word, every count, every
// pixel including unused slots, and the R5MASK/BIN contents, and fails the
// run on any mismatch. --omit deliberately skips the actual execution of the
// first nonempty bin while still emitting its (zeroed) PIX line, so the
// pixel check fails and the process exits nonzero. This proves the mismatch
// path instead of asserting it.
//
// Hardware and debug discipline (decision 0017: never tune the comparison
// after observing GPU output, and never hide a GPU/runtime fault behind a
// silent fallback): the device must be a hardware D3D12 device created with
// the debug layer plus GPU-based validation (GBV); the info queue is
// mandatory, WARP and non-debug fallbacks are rejected, and the run fails
// when the debug layer reports an error/corruption after fence retirement.
// Every other message (adapter, debug-layer status, progress, errors) goes
// to stderr. Exit code is 0 only on full success.

#include "geometry.h"

#include <windows.h>

#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using Microsoft::WRL::ComPtr;

constexpr uint32_t kMaxLeaves = 65535;      // Upper dispatch bound; larger inputs are rejected.
constexpr uint32_t kThreadGroupSize = 64;   // Must match [numthreads(64,1,1)] in cull.hlsl.
constexpr uint32_t kSentinel = 0xFFFFFFFFu; // Output fill; any surviving word fails the run.
constexpr uint32_t kDiagWidth = 64;         // Diagnostic pixels per row; matches the bin capacity.
static_assert(sizeof(float) == 4, "binary32 floats required");

// Input row mirrored from the packed blob: uint32 ID + six binary32 bounds.
// 28 bytes with 4-byte alignment, matching LeafInput in cull.hlsl.
struct InputLeaf {
    uint32_t id;
    float bounds[6];
};
static_assert(sizeof(InputLeaf) == 28, "input row must stay 28 bytes");
static_assert(alignof(InputLeaf) <= 4, "input rows must pack without padding");

// Output row mirrored from MaskOutput in cull.hlsl. The GPU must write all
// three words; the host pre-fills them with kSentinel.
struct OutputMask {
    uint32_t id;
    uint32_t pip;
    uint32_t main;
};
static_assert(sizeof(OutputMask) == 12, "output row must stay 12 bytes");

// Constant buffer mirrored from cbuffer Camera in cull.hlsl (row-major
// matrices in blob order, then the leaf count). D3D12 CBVs need a
// 256-multiple size, so the upload holds 512 bytes while the shader reads
// the first 272.
struct CameraConstants {
    float pipView[16];
    float pipProj[16];
    float mainView[16];
    float mainProj[16];
    uint32_t count;
    uint32_t pad[3];
};
static_assert(sizeof(CameraConstants) == 272, "constant buffer must stay 272 bytes");

// One indirect draw argument, byte-identical to
// D3D12_DRAW_INDEXED_ARGUMENTS and to DrawIndexedArgs in indirect.hlsl.
struct DrawIndexedArgs {
    uint32_t indexCount;
    uint32_t instanceCount;
    uint32_t startIndex;
    int32_t baseVertex;
    uint32_t startInstance;
};
static_assert(sizeof(DrawIndexedArgs) == 20, "indirect arg must stay 20 bytes");

// Diagnostic vertex shader: one small triangle strictly inside pixel
// (rank, binIndex) of a kDiagWidth x numBins R32_UINT target. The leaf ID
// comes from the same bins buffer the indirect kernel consumed, so pixels
// prove the bin contents reached the rasterizer while the argument
// readback proves the draws were driven by the kernel output.
const char kDiagVs[] =
    "cbuffer DiagConstants : register(b0)\n"
    "{\n"
    "    uint gBinIndex;\n"
    "    uint gWidth;\n"
    "    uint gHeight;\n"
    "    uint gPad;\n"
    "};\n"
    "StructuredBuffer<uint> gBins : register(t0);\n"
    "struct VSOut\n"
    "{\n"
    "    float4 pos : SV_Position;\n"
    "    nointerpolation uint id : TEXCOORD0;\n"
    "};\n"
    "VSOut VSMain(uint vid : SV_VertexID, uint iid : SV_InstanceID)\n"
    "{\n"
    "    uint leaf = gBins[gBinIndex * 65 + 1 + iid];\n"
    "    float2 off = (vid == 0) ? float2(0.1f, 0.1f)\n"
    "        : ((vid == 1) ? float2(0.9f, 0.1f) : float2(0.5f, 0.9f));\n"
    "    float px = float(iid) + off.x;\n"
    "    float py = float(gBinIndex) + off.y;\n"
    "    float nx = px * 2.0f / float(gWidth) - 1.0f;\n"
    "    float ny = 1.0f - py * 2.0f / float(gHeight);\n"
    "    VSOut o;\n"
    "    o.pos = float4(nx, ny, 0.0f, 1.0f);\n"
    "    o.id = leaf;\n"
    "    return o;\n"
    "}\n";
const char kDiagPs[] =
    "struct PSIn\n"
    "{\n"
    "    float4 pos : SV_Position;\n"
    "    nointerpolation uint id : TEXCOORD0;\n"
    "};\n"
    "uint PSMain(PSIn i) : SV_Target0\n"
    "{\n"
    "    return i.id;\n"
    "}\n";

void Fail(const std::string &message) {
    std::cerr << "visibility12: error: " << message << "\n";
}

[[noreturn]] void Throw(const std::string &what) {
    throw std::runtime_error("visibility12: " + what);
}

void Check(HRESULT hr, const char *operation) {
    if (FAILED(hr)) {
        char text[192];
        std::snprintf(text, sizeof(text), "%s failed: HRESULT 0x%08lX", operation,
                      static_cast<unsigned long>(hr));
        Throw(text);
    }
}

// Drain the D3D12 info queue: warnings are diagnostics, while any
// error/corruption message fails the run. Returns true when an
// error/corruption was observed. Must be called after fence retirement so
// queued GPU-validation messages have landed.
bool DrainInfoQueue(ID3D12InfoQueue *queue) {
    bool bad = false;
    const UINT64 total = queue->GetNumStoredMessagesAllowedByRetrievalFilter();
    for (UINT64 i = 0; i < total; ++i) {
        SIZE_T size = 0;
        if (FAILED(queue->GetMessage(i, nullptr, &size)))
            Throw("cannot query debug message size");
        std::vector<char> bytes(size);
        auto *msg = reinterpret_cast<D3D12_MESSAGE *>(bytes.data());
        if (FAILED(queue->GetMessage(i, msg, &size)))
            Throw("cannot read debug message");
        const char *text = msg->pDescription ? msg->pDescription : "(no description)";
        if (msg->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION ||
            msg->Severity == D3D12_MESSAGE_SEVERITY_ERROR) {
            std::cerr << "visibility12: D3D12 debug error: " << text << "\n";
            bad = true;
        } else if (msg->Severity == D3D12_MESSAGE_SEVERITY_WARNING) {
            std::cerr << "visibility12: D3D12 debug warning: " << text << "\n";
        }
    }
    queue->ClearStoredMessages();
    return bad;
}

ComPtr<ID3DBlob> CompileFile(const wchar_t *path, const char *entry, const char *profile) {
    ComPtr<ID3DBlob> code, errors;
    const HRESULT hr = D3DCompileFromFile(
        path, nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, entry, profile,
        D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &errors);
    if (errors && errors->GetBufferSize() > 0) {
        const auto *text = static_cast<const char *>(errors->GetBufferPointer());
        std::cerr << "visibility12: shader compiler output:\n"
                  << std::string(text, text + errors->GetBufferSize());
        if (!SUCCEEDED(hr))
            std::cerr << "\n";
    }
    if (FAILED(hr))
        Throw("shader compilation failed");
    if (!code || code->GetBufferSize() == 0)
        Throw("shader compiler produced no bytecode");
    return code;
}

ComPtr<ID3DBlob> CompileSource(const char *source, const char *entry, const char *profile,
                               const char *name) {
    ComPtr<ID3DBlob> code, errors;
    const HRESULT hr = D3DCompile(source, std::strlen(source), name, nullptr, nullptr, entry,
                                  profile, D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &errors);
    if (errors && errors->GetBufferSize() > 0) {
        const auto *text = static_cast<const char *>(errors->GetBufferPointer());
        std::cerr << "visibility12: shader compiler output (" << name << "):\n"
                  << std::string(text, text + errors->GetBufferSize());
        if (!SUCCEEDED(hr))
            std::cerr << "\n";
    }
    if (FAILED(hr))
        Throw(std::string("diagnostic shader compilation failed: ") + name);
    if (!code || code->GetBufferSize() == 0)
        Throw("diagnostic shader compiler produced no bytecode");
    return code;
}

// Fence retirement with explicit device-removed handling. Pending work on
// timeout is fatal: returning while the GPU is still running would let later
// readbacks race the diagnostic draws.
void Retire(ID3D12CommandQueue *queue, ID3D12Fence *fence, ID3D12Device *device, HANDLE event,
            uint64_t value) {
    Check(queue->Signal(fence, value), "Signal");
    if (fence->GetCompletedValue() < value) {
        Check(fence->SetEventOnCompletion(value, event), "SetEventOnCompletion");
        const DWORD waited = WaitForSingleObject(event, 30000);
        if (waited != WAIT_OBJECT_0)
            Throw("fence wait failed");
    }
    if (FAILED(device->GetDeviceRemovedReason()))
        Throw("D3D12 device removed during fence retirement");
    if (fence->GetCompletedValue() < value)
        Throw("fence retirement timed out; GPU work may still be in flight");
}

void Transition(ID3D12GraphicsCommandList *list, ID3D12Resource *resource,
                D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    if (before == after)
        return;
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.Transition.pResource = resource;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = before;
    barrier.Transition.StateAfter = after;
    list->ResourceBarrier(1, &barrier);
}

void UavBarrier(ID3D12GraphicsCommandList *list, ID3D12Resource *resource) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
    barrier.UAV.pResource = resource;
    list->ResourceBarrier(1, &barrier);
}

ComPtr<ID3D12Resource> MakeBuffer(ID3D12Device *device, D3D12_HEAP_TYPE heapType, uint64_t size,
                                  D3D12_RESOURCE_STATES state, const char *what) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = heapType;
    heap.CreationNodeMask = 1;
    heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> buffer;
    Check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
                                          IID_PPV_ARGS(&buffer)),
          what);
    return buffer;
}

void UploadBytes(ID3D12Resource *upload, const void *data, size_t size, const char *what) {
    void *mapped = nullptr;
    const D3D12_RANGE noRead{0, 0};
    Check(upload->Map(0, &noRead, &mapped), what);
    std::memcpy(mapped, data, size);
    upload->Unmap(0, nullptr);
}

// Shared compute root signature for the cull and indirect kernels. Both use
// b0 as a root CBV, t0 as one SRV, and u0/u1 as two consecutive UAVs.
ComPtr<ID3D12RootSignature> MakeComputeRootSignature(ID3D12Device *device) {
    D3D12_DESCRIPTOR_RANGE srvRange{};
    srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srvRange.NumDescriptors = 1;
    srvRange.BaseShaderRegister = 0;
    srvRange.RegisterSpace = 0;
    srvRange.OffsetInDescriptorsFromTableStart = 0;
    D3D12_DESCRIPTOR_RANGE uavRange{};
    uavRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    uavRange.NumDescriptors = 2;
    uavRange.BaseShaderRegister = 0;
    uavRange.RegisterSpace = 0;
    uavRange.OffsetInDescriptorsFromTableStart = 0;
    D3D12_ROOT_PARAMETER params[3]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[0].Descriptor.ShaderRegister = 0;
    params[0].Descriptor.RegisterSpace = 0;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1;
    params[1].DescriptorTable.pDescriptorRanges = &srvRange;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[2].DescriptorTable.NumDescriptorRanges = 1;
    params[2].DescriptorTable.pDescriptorRanges = &uavRange;
    params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = 3;
    desc.pParameters = params;
    desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_NONE;
    ComPtr<ID3DBlob> blob, errors;
    Check(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors),
          "serialize compute root signature");
    ComPtr<ID3D12RootSignature> root;
    Check(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                      IID_PPV_ARGS(&root)),
          "create compute root signature");
    return root;
}

// Diagnostic graphics root signature: three b0 constants for the vertex
// shader plus one t0 SRV (the bins buffer) for the vertex shader.
ComPtr<ID3D12RootSignature> MakeGraphicsRootSignature(ID3D12Device *device) {
    D3D12_DESCRIPTOR_RANGE srvRange{};
    srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srvRange.NumDescriptors = 1;
    srvRange.BaseShaderRegister = 0;
    srvRange.RegisterSpace = 0;
    srvRange.OffsetInDescriptorsFromTableStart = 0;
    D3D12_ROOT_PARAMETER params[2]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0;
    params[0].Constants.RegisterSpace = 0;
    params[0].Constants.Num32BitValues = 3;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1;
    params[1].DescriptorTable.pDescriptorRanges = &srvRange;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = 2;
    desc.pParameters = params;
    desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT |
                 D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS |
                 D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS |
                 D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS |
                 D3D12_ROOT_SIGNATURE_FLAG_DENY_PIXEL_SHADER_ROOT_ACCESS;
    ComPtr<ID3DBlob> blob, errors;
    Check(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors),
          "serialize graphics root signature");
    ComPtr<ID3D12RootSignature> root;
    Check(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                      IID_PPV_ARGS(&root)),
          "create graphics root signature");
    return root;
}

int Run(const wchar_t *geometryPath, const wchar_t *cullPath, const wchar_t *indirectPath,
        bool omit) {
    visibility::Geometry geo;
    try {
        geo = visibility::read(geometryPath);
    } catch (const std::exception &e) {
        Fail(std::string("cannot read geometry: ") + e.what());
        return 1;
    }
    if (geo.leaves.empty()) {
        Fail("geometry holds no leaves");
        return 1;
    }
    if (geo.leaves.size() > kMaxLeaves) {
        Fail("leaf count " + std::to_string(geo.leaves.size()) + " exceeds limit " +
             std::to_string(kMaxLeaves));
        return 1;
    }
    const uint32_t count = static_cast<uint32_t>(geo.leaves.size());
    const uint32_t groups = (count + kThreadGroupSize - 1) / kThreadGroupSize;
    constexpr uint32_t kBinStride = kThreadGroupSize + 1; // count word plus 64 IDs.
    const uint32_t numBins = groups * 2;                 // PiP bin then main bin per group.

    // Compile every shader before touching the GPU so a typo cannot be
    // mistaken for a device failure. cull.hlsl stays unchanged (shared with
    // visibility11); indirect.hlsl lowers bins to indirect arguments.
    ComPtr<ID3DBlob> cullCode, indirectCode, diagVs, diagPs;
    try {
        cullCode = CompileFile(cullPath, "CSMain", "cs_5_0");
        indirectCode = CompileFile(indirectPath, "CSMain", "cs_5_0");
        diagVs = CompileSource(kDiagVs, "VSMain", "vs_5_0", "visibility12 diagnostic VS");
        diagPs = CompileSource(kDiagPs, "PSMain", "ps_5_0", "visibility12 diagnostic PS");
    } catch (const std::exception &e) {
        Fail(e.what());
        return 1;
    }

    // Mandatory hardware device with the debug layer and GPU-based
    // validation; no WARP or non-debug fallback (a silent fallback would
    // launder hardware faults).
    ComPtr<ID3D12Debug> debug;
    if (FAILED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) {
        Fail("debug layer unavailable; install Windows Graphics Tools and retry");
        return 1;
    }
    debug->EnableDebugLayer();
    ComPtr<ID3D12Debug1> debug1;
    if (FAILED(debug.As(&debug1))) {
        Fail("ID3D12Debug1 unavailable; cannot enable GPU-based validation");
        return 1;
    }
    debug1->SetEnableGPUBasedValidation(TRUE);
    ComPtr<IDXGIFactory4> factory;
    Check(CreateDXGIFactory2(DXGI_CREATE_FACTORY_DEBUG, IID_PPV_ARGS(&factory)),
          "CreateDXGIFactory2");
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            adapter.Reset();
            continue;
        }
        if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0,
                                        __uuidof(ID3D12Device), nullptr)))
            break;
        adapter.Reset();
    }
    if (!adapter) {
        Fail("no hardware D3D12 adapter found");
        return 1;
    }
    {
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc))) {
            Fail("cannot query the D3D12 adapter");
            return 1;
        }
        char name[128] = {};
        WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name), nullptr,
                            nullptr);
        std::cerr << "visibility12: adapter: " << name
                  << "; debug layer: enabled; GBV: enabled\n";
    }
    ComPtr<ID3D12Device> device;
    if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) {
        Fail("hardware D3D12 device creation failed");
        return 1;
    }
    ComPtr<ID3D12InfoQueue> queue;
    if (FAILED(device.As(&queue))) {
        Fail("debug info queue unavailable on the D3D12 device");
        return 1;
    }
    queue->ClearStoredMessages();

    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ComPtr<ID3D12CommandQueue> cmdQueue;
    try {
        Check(device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&cmdQueue)), "CreateCommandQueue");
    } catch (const std::exception &e) {
        Fail(e.what());
        return 1;
    }
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    HANDLE fenceEvent = nullptr;
    try {
        Check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                             IID_PPV_ARGS(&allocator)),
              "CreateCommandAllocator");
        Check(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(),
                                        nullptr, IID_PPV_ARGS(&list)),
              "CreateCommandList");
        Check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "CreateFence");
    } catch (const std::exception &e) {
        Fail(e.what());
        return 1;
    }
    fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!fenceEvent) {
        Fail("CreateEvent failed");
        return 1;
    }

    // ---- Host-side staging images (sentinels prove the GPU wrote them) ----
    std::vector<InputLeaf> inputs(count);
    for (size_t i = 0; i < geo.leaves.size(); ++i) {
        inputs[i].id = geo.leaves[i].id;
        for (int j = 0; j < 6; ++j)
            inputs[i].bounds[j] = geo.leaves[i].bounds[j];
    }
    std::vector<OutputMask> maskInit(count, {kSentinel, kSentinel, kSentinel});
    std::vector<uint32_t> binsInit(static_cast<size_t>(numBins) * kBinStride, 0);
    for (size_t i = 0; i < binsInit.size(); i += kBinStride)
        binsInit[i] = kSentinel;
    const size_t argsPerBin = 64;
    const size_t argsCount = static_cast<size_t>(numBins) * argsPerBin;
    std::vector<DrawIndexedArgs> argsInit(argsCount);
    std::memset(argsInit.data(), 0xFF, argsCount * sizeof(DrawIndexedArgs));
    std::vector<uint32_t> countsInit(numBins, kSentinel);
    CameraConstants camera{};
    for (int j = 0; j < 16; ++j) {
        camera.pipView[j] = geo.matrices[0][j];
        camera.pipProj[j] = geo.matrices[1][j];
        camera.mainView[j] = geo.matrices[2][j];
        camera.mainProj[j] = geo.matrices[3][j];
    }
    camera.count = count;
    struct IndirectConstants {
        uint32_t numBins;
        uint32_t pad[3];
    };
    IndirectConstants indirectCb{numBins, {0, 0, 0}};

    const uint64_t inputsBytes = static_cast<uint64_t>(count) * sizeof(InputLeaf);
    const uint64_t masksBytes = static_cast<uint64_t>(count) * sizeof(OutputMask);
    const uint64_t binsBytes = static_cast<uint64_t>(numBins) * kBinStride * sizeof(uint32_t);
    const uint64_t argsBytes = static_cast<uint64_t>(argsCount) * sizeof(DrawIndexedArgs);
    const uint64_t countsBytes = static_cast<uint64_t>(numBins) * sizeof(uint32_t);
    const uint64_t cameraBytes = 512;   // 272 used; D3D12 CBVs need a 256-multiple.
    const uint64_t indirectCbBytes = 256;

    ComPtr<ID3D12Resource> leavesBuf, masksBuf, binsBuf, argsBuf, countsBuf;
    ComPtr<ID3D12Resource> leavesUp, masksUp, binsUp, argsUp, countsUp;
    ComPtr<ID3D12Resource> cameraBuf, indirectCbBuf, indexUp;
    try {
        leavesBuf = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_DEFAULT, inputsBytes,
                               D3D12_RESOURCE_STATE_COPY_DEST, "create leaf buffer");
        masksBuf = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_DEFAULT, masksBytes,
                              D3D12_RESOURCE_STATE_COPY_DEST, "create mask buffer");
        binsBuf = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_DEFAULT, binsBytes,
                             D3D12_RESOURCE_STATE_COPY_DEST, "create bin buffer");
        argsBuf = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_DEFAULT, argsBytes,
                             D3D12_RESOURCE_STATE_COPY_DEST, "create args buffer");
        countsBuf = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_DEFAULT, countsBytes,
                               D3D12_RESOURCE_STATE_COPY_DEST, "create count buffer");
        leavesUp = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_UPLOAD, inputsBytes,
                              D3D12_RESOURCE_STATE_GENERIC_READ, "create leaf upload");
        masksUp = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_UPLOAD, masksBytes,
                             D3D12_RESOURCE_STATE_GENERIC_READ, "create mask upload");
        binsUp = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_UPLOAD, binsBytes,
                            D3D12_RESOURCE_STATE_GENERIC_READ, "create bin upload");
        argsUp = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_UPLOAD, argsBytes,
                            D3D12_RESOURCE_STATE_GENERIC_READ, "create args upload");
        countsUp = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_UPLOAD, countsBytes,
                              D3D12_RESOURCE_STATE_GENERIC_READ, "create count upload");
        cameraBuf = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_UPLOAD, cameraBytes,
                               D3D12_RESOURCE_STATE_GENERIC_READ, "create camera CB");
        indirectCbBuf = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_UPLOAD, indirectCbBytes,
                                   D3D12_RESOURCE_STATE_GENERIC_READ, "create indirect CB");
        UploadBytes(leavesUp.Get(), inputs.data(), static_cast<size_t>(inputsBytes), "map leaves");
        UploadBytes(masksUp.Get(), maskInit.data(), static_cast<size_t>(masksBytes), "map masks");
        UploadBytes(binsUp.Get(), binsInit.data(), static_cast<size_t>(binsBytes), "map bins");
        UploadBytes(argsUp.Get(), argsInit.data(), static_cast<size_t>(argsBytes), "map args");
        UploadBytes(countsUp.Get(), countsInit.data(), static_cast<size_t>(countsBytes),
                    "map counts");
        {
            std::vector<uint8_t> cameraImage(static_cast<size_t>(cameraBytes), 0);
            std::memcpy(cameraImage.data(), &camera, sizeof(camera));
            UploadBytes(cameraBuf.Get(), cameraImage.data(), cameraImage.size(), "map camera");
        }
        {
            std::vector<uint8_t> indirectImage(static_cast<size_t>(indirectCbBytes), 0);
            std::memcpy(indirectImage.data(), &indirectCb, sizeof(indirectCb));
            UploadBytes(indirectCbBuf.Get(), indirectImage.data(), indirectImage.size(),
                        "map indirect CB");
        }
        const uint16_t kIndices[3] = {0, 1, 2};
        indexUp = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_UPLOAD, sizeof(kIndices),
                             D3D12_RESOURCE_STATE_GENERIC_READ, "create index buffer");
        UploadBytes(indexUp.Get(), kIndices, sizeof(kIndices), "map indices");
    } catch (const std::exception &e) {
        if (fenceEvent)
            CloseHandle(fenceEvent);
        Fail(e.what());
        return 1;
    }

    // ---- Diagnostic R32_UINT target: 64 columns x numBins rows ----
    D3D12_RESOURCE_DESC texDesc{};
    texDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    texDesc.Width = kDiagWidth;
    texDesc.Height = numBins;
    texDesc.DepthOrArraySize = 1;
    texDesc.MipLevels = 1;
    texDesc.Format = DXGI_FORMAT_R32_UINT;
    texDesc.SampleDesc.Count = 1;
    texDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    texDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE texClear{};
    texClear.Format = DXGI_FORMAT_R32_UINT;
    texClear.Color[0] = texClear.Color[1] = texClear.Color[2] = texClear.Color[3] = 0.0f;
    ComPtr<ID3D12Resource> diagTarget;
    {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask = 1;
        heap.VisibleNodeMask = 1;
        if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &texDesc,
                                                   D3D12_RESOURCE_STATE_RENDER_TARGET, &texClear,
                                                   IID_PPV_ARGS(&diagTarget)))) {
            CloseHandle(fenceEvent);
            Fail("create diagnostic target failed");
            return 1;
        }
    }
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT texFootprint{};
    UINT texRows = 0;
    UINT64 texRowBytes = 0, texTotal = 0;
    device->GetCopyableFootprints(&texDesc, 0, 1, 0, &texFootprint, &texRows, &texRowBytes,
                                  &texTotal);
    ComPtr<ID3D12Resource> masksRead, binsRead, argsRead, countsRead, texRead;
    try {
        masksRead = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_READBACK, masksBytes,
                               D3D12_RESOURCE_STATE_COPY_DEST, "create mask readback");
        binsRead = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_READBACK, binsBytes,
                              D3D12_RESOURCE_STATE_COPY_DEST, "create bin readback");
        argsRead = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_READBACK, argsBytes,
                              D3D12_RESOURCE_STATE_COPY_DEST, "create args readback");
        countsRead = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_READBACK, countsBytes,
                                D3D12_RESOURCE_STATE_COPY_DEST, "create count readback");
        texRead = MakeBuffer(device.Get(), D3D12_HEAP_TYPE_READBACK, texTotal,
                             D3D12_RESOURCE_STATE_COPY_DEST, "create texture readback");
    } catch (const std::exception &e) {
        CloseHandle(fenceEvent);
        Fail(e.what());
        return 1;
    }

    // ---- Descriptor heaps and views ----
    // CBV_SRV_UAV heap slots: 0 leaves SRV, 1 masks UAV, 2 bins UAV, 3 bins
    // SRV, 4 args UAV, 5 counts UAV. Constant buffers use root descriptors.
    ComPtr<ID3D12DescriptorHeap> viewHeap, rtvHeap;
    UINT viewStep = 0;
    D3D12_GPU_DESCRIPTOR_HANDLE leavesSrvGpu{}, masksUavGpu{}, binsSrvGpu{}, argsUavGpu{};
    try {
        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heapDesc.NumDescriptors = 8;
        heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        Check(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&viewHeap)),
              "CreateDescriptorHeap");
        viewStep = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{};
        rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        rtvDesc.NumDescriptors = 1;
        Check(device->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(&rtvHeap)), "CreateRtvHeap");
        auto cpu = [&](UINT i) {
            D3D12_CPU_DESCRIPTOR_HANDLE h = viewHeap->GetCPUDescriptorHandleForHeapStart();
            h.ptr += static_cast<SIZE_T>(viewStep) * i;
            return h;
        };
        auto gpu = [&](UINT i) {
            D3D12_GPU_DESCRIPTOR_HANDLE h = viewHeap->GetGPUDescriptorHandleForHeapStart();
            h.ptr += static_cast<UINT64>(viewStep) * i;
            return h;
        };
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_UNKNOWN;
        srv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Buffer.NumElements = count;
        srv.Buffer.StructureByteStride = sizeof(InputLeaf);
        device->CreateShaderResourceView(leavesBuf.Get(), &srv, cpu(0));
        D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
        uav.Format = DXGI_FORMAT_UNKNOWN;
        uav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
        uav.Buffer.NumElements = count;
        uav.Buffer.StructureByteStride = sizeof(OutputMask);
        device->CreateUnorderedAccessView(masksBuf.Get(), nullptr, &uav, cpu(1));
        uav.Buffer.NumElements = numBins * kBinStride;
        uav.Buffer.StructureByteStride = sizeof(uint32_t);
        device->CreateUnorderedAccessView(binsBuf.Get(), nullptr, &uav, cpu(2));
        srv.Buffer.NumElements = numBins * kBinStride;
        srv.Buffer.StructureByteStride = sizeof(uint32_t);
        device->CreateShaderResourceView(binsBuf.Get(), &srv, cpu(3));
        uav.Buffer.NumElements = static_cast<UINT>(argsCount);
        uav.Buffer.StructureByteStride = sizeof(DrawIndexedArgs);
        device->CreateUnorderedAccessView(argsBuf.Get(), nullptr, &uav, cpu(4));
        uav.Buffer.NumElements = numBins;
        uav.Buffer.StructureByteStride = sizeof(uint32_t);
        device->CreateUnorderedAccessView(countsBuf.Get(), nullptr, &uav, cpu(5));
        leavesSrvGpu = gpu(0);
        masksUavGpu = gpu(1);
        binsSrvGpu = gpu(3);
        argsUavGpu = gpu(4);
        const D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtvHeap->GetCPUDescriptorHandleForHeapStart();
        device->CreateRenderTargetView(diagTarget.Get(), nullptr, rtv);
    } catch (const std::exception &e) {
        CloseHandle(fenceEvent);
        Fail(e.what());
        return 1;
    }
    const D3D12_CPU_DESCRIPTOR_HANDLE diagRtv = rtvHeap->GetCPUDescriptorHandleForHeapStart();

    // ---- Pipeline state ----
    ComPtr<ID3D12RootSignature> computeRoot, graphicsRoot;
    ComPtr<ID3D12PipelineState> cullPso, indirectPso, diagPso;
    ComPtr<ID3D12CommandSignature> indirectSig;
    try {
        computeRoot = MakeComputeRootSignature(device.Get());
        graphicsRoot = MakeGraphicsRootSignature(device.Get());
        D3D12_COMPUTE_PIPELINE_STATE_DESC csDesc{};
        csDesc.pRootSignature = computeRoot.Get();
        csDesc.CS.pShaderBytecode = cullCode->GetBufferPointer();
        csDesc.CS.BytecodeLength = cullCode->GetBufferSize();
        Check(device->CreateComputePipelineState(&csDesc, IID_PPV_ARGS(&cullPso)),
              "create cull PSO");
        csDesc.CS.pShaderBytecode = indirectCode->GetBufferPointer();
        csDesc.CS.BytecodeLength = indirectCode->GetBufferSize();
        Check(device->CreateComputePipelineState(&csDesc, IID_PPV_ARGS(&indirectPso)),
              "create indirect PSO");
        D3D12_GRAPHICS_PIPELINE_STATE_DESC gfx{};
        gfx.pRootSignature = graphicsRoot.Get();
        gfx.VS.pShaderBytecode = diagVs->GetBufferPointer();
        gfx.VS.BytecodeLength = diagVs->GetBufferSize();
        gfx.PS.pShaderBytecode = diagPs->GetBufferPointer();
        gfx.PS.BytecodeLength = diagPs->GetBufferSize();
        gfx.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        gfx.RTVFormats[0] = DXGI_FORMAT_R32_UINT;
        gfx.NumRenderTargets = 1;
        gfx.SampleDesc.Count = 1;
        gfx.SampleMask = UINT_MAX;
        gfx.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        gfx.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        gfx.RasterizerState.DepthClipEnable = TRUE;
        gfx.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        Check(device->CreateGraphicsPipelineState(&gfx, IID_PPV_ARGS(&diagPso)),
              "create diagnostic PSO");
        D3D12_INDIRECT_ARGUMENT_DESC argDesc{};
        argDesc.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
        D3D12_COMMAND_SIGNATURE_DESC sigDesc{};
        sigDesc.ByteStride = sizeof(DrawIndexedArgs);
        sigDesc.NumArgumentDescs = 1;
        sigDesc.pArgumentDescs = &argDesc;
        sigDesc.NodeMask = 0;
        Check(device->CreateCommandSignature(&sigDesc, graphicsRoot.Get(),
                                             IID_PPV_ARGS(&indirectSig)),
              "create indirect command signature");
    } catch (const std::exception &e) {
        CloseHandle(fenceEvent);
        Fail(e.what());
        return 1;
    }

    // ---- Record: upload, cull, indirect lowering, diagnostic draws ----
    std::cerr << "visibility12: culling " << count << " leaves from frame " << geo.frame << "\n";
    try {
        list->CopyBufferRegion(leavesBuf.Get(), 0, leavesUp.Get(), 0, inputsBytes);
        list->CopyBufferRegion(masksBuf.Get(), 0, masksUp.Get(), 0, masksBytes);
        list->CopyBufferRegion(binsBuf.Get(), 0, binsUp.Get(), 0, binsBytes);
        list->CopyBufferRegion(argsBuf.Get(), 0, argsUp.Get(), 0, argsBytes);
        list->CopyBufferRegion(countsBuf.Get(), 0, countsUp.Get(), 0, countsBytes);
        Transition(list.Get(), leavesBuf.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                   D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        Transition(list.Get(), masksBuf.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                   D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        Transition(list.Get(), binsBuf.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                   D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        Transition(list.Get(), argsBuf.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                   D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        Transition(list.Get(), countsBuf.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
                   D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        ID3D12DescriptorHeap *heaps[] = {viewHeap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        // Cull: one thread per leaf over both cameras (same cull.hlsl as D3D11).
        list->SetComputeRootSignature(computeRoot.Get());
        list->SetPipelineState(cullPso.Get());
        list->SetComputeRootConstantBufferView(0, cameraBuf->GetGPUVirtualAddress());
        list->SetComputeRootDescriptorTable(1, leavesSrvGpu);
        list->SetComputeRootDescriptorTable(2, masksUavGpu); // slots 1-2: masks, bins.
        list->Dispatch(groups, 1, 1);
        UavBarrier(list.Get(), masksBuf.Get());
        UavBarrier(list.Get(), binsBuf.Get());
        // Lowering: one group per bin, one lane per slot.
        Transition(list.Get(), binsBuf.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                   D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        list->SetPipelineState(indirectPso.Get());
        list->SetComputeRootConstantBufferView(0, indirectCbBuf->GetGPUVirtualAddress());
        list->SetComputeRootDescriptorTable(1, binsSrvGpu);
        list->SetComputeRootDescriptorTable(2, argsUavGpu); // slots 4-5: args, counts.
        list->Dispatch(numBins, 1, 1);
        UavBarrier(list.Get(), argsBuf.Get());
        UavBarrier(list.Get(), countsBuf.Get());

        // Submission 1 ends with the lowering readback. The diagnostic draws
        // need the bins first (--omit skips the first nonempty bin), so the
        // draws run in a second submission below after host validation.
        Transition(list.Get(), argsBuf.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                   D3D12_RESOURCE_STATE_COPY_SOURCE);
        Transition(list.Get(), countsBuf.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                   D3D12_RESOURCE_STATE_COPY_SOURCE);
        Transition(list.Get(), binsBuf.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                   D3D12_RESOURCE_STATE_COPY_SOURCE);
        Transition(list.Get(), masksBuf.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                   D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyBufferRegion(masksRead.Get(), 0, masksBuf.Get(), 0, masksBytes);
        list->CopyBufferRegion(binsRead.Get(), 0, binsBuf.Get(), 0, binsBytes);
        list->CopyBufferRegion(argsRead.Get(), 0, argsBuf.Get(), 0, argsBytes);
        list->CopyBufferRegion(countsRead.Get(), 0, countsBuf.Get(), 0, countsBytes);
        Check(list->Close(), "Close command list");
    } catch (const std::exception &e) {
        CloseHandle(fenceEvent);
        Fail(e.what());
        return 1;
    }
    try {
        ID3D12CommandList *lists[] = {list.Get()};
        cmdQueue->ExecuteCommandLists(1, lists);
        Retire(cmdQueue.Get(), fence.Get(), device.Get(), fenceEvent, 1);
    } catch (const std::exception &e) {
        CloseHandle(fenceEvent);
        Fail(e.what());
        return 1;
    }
    bool debugBad = false;
    try {
        debugBad = DrainInfoQueue(queue.Get());
    } catch (const std::exception &e) {
        CloseHandle(fenceEvent);
        Fail(e.what());
        return 1;
    }

    // ---- Host validation of submission 1 (masks, bins, args, counts) ----
    std::vector<OutputMask> masks(count);
    std::vector<uint32_t> bins(static_cast<size_t>(numBins) * kBinStride);
    std::vector<DrawIndexedArgs> args(argsCount);
    std::vector<uint32_t> lowered(numBins);
    try {
        auto mapRead = [&](ID3D12Resource *res, void *dst, uint64_t size, const char *what) {
            void *mapped = nullptr;
            D3D12_RANGE read{0, static_cast<SIZE_T>(size)};
            Check(res->Map(0, &read, &mapped), what);
            std::memcpy(dst, mapped, static_cast<size_t>(size));
            res->Unmap(0, nullptr);
        };
        mapRead(masksRead.Get(), masks.data(), masksBytes, "map mask readback");
        mapRead(binsRead.Get(), bins.data(), binsBytes, "map bin readback");
        mapRead(argsRead.Get(), args.data(), argsBytes, "map args readback");
        mapRead(countsRead.Get(), lowered.data(), countsBytes, "map count readback");
    } catch (const std::exception &e) {
        CloseHandle(fenceEvent);
        Fail(e.what());
        return 1;
    }
    bool ok = true;
    const auto check = [&](bool cond, const std::string &message) {
        if (!cond) {
            std::cerr << "visibility12: error: " << message << "\n";
            ok = false;
        }
    };
    for (uint32_t i = 0; i < count; ++i) {
        if (masks[i].id != inputs[i].id || masks[i].pip > 1 || masks[i].main > 1) {
            check(false, "GPU output row " + std::to_string(i) + " is invalid " +
                              "(id/order mismatch or surviving sentinel); failing");
            break;
        }
    }
    for (uint32_t b = 0; b < numBins && ok; ++b) {
        const uint32_t *bin = bins.data() + static_cast<size_t>(b) * kBinStride;
        if (bin[0] > kThreadGroupSize) {
            check(false, "missing or overflowing bin " + std::to_string(b));
            break;
        }
        for (uint32_t i = 1; i <= kThreadGroupSize; ++i) {
            if ((bin[i] != 0) != (i <= bin[0])) {
                check(false, "bin " + std::to_string(b) + ": unwritten ID or write past bin count");
                break;
            }
        }
    }
    for (uint32_t b = 0; b < numBins && ok; ++b) {
        const uint32_t *bin = bins.data() + static_cast<size_t>(b) * kBinStride;
        if (lowered[b] != bin[0]) {
            check(false, "bin " + std::to_string(b) + ": lowered count " +
                              std::to_string(lowered[b]) + " != bin count " + std::to_string(bin[0]));
            break;
        }
        for (uint32_t s = 0; s < kThreadGroupSize; ++s) {
            const DrawIndexedArgs &a = args[static_cast<size_t>(b) * argsPerBin + s];
            if (s < bin[0]) {
                if (a.indexCount != 3 || a.instanceCount != 1 || a.startIndex != 0 ||
                    a.baseVertex != 0 || a.startInstance != s) {
                    check(false, "bin " + std::to_string(b) + " slot " + std::to_string(s) +
                                      ": unexpected indirect argument");
                    break;
                }
            } else if (a.indexCount != 0 || a.instanceCount != 0 || a.startIndex != 0 ||
                       a.baseVertex != 0 || a.startInstance != 0) {
                check(false, "bin " + std::to_string(b) + " slot " + std::to_string(s) +
                                  ": unused argument is not inert");
                break;
            }
        }
    }
    uint32_t omitBin = UINT32_MAX;
    if (ok && omit) {
        for (uint32_t b = 0; b < numBins; ++b) {
            if (bins[static_cast<size_t>(b) * kBinStride] > 0) {
                omitBin = b;
                break;
            }
        }
        if (omitBin == UINT32_MAX) {
            CloseHandle(fenceEvent);
            Fail("--omit requested but every bin is empty; nothing to suppress");
            return 1;
        }
        std::cerr << "visibility12: --omit: suppressing execution of first nonempty bin "
                  << omitBin << "\n";
    }
    if (debugBad) {
        CloseHandle(fenceEvent);
        Fail("D3D12 debug layer reported errors; failing");
        return 1;
    }
    if (!ok) {
        // Bins or arguments are unusable; running draws against them could
        // fault, so still emit the mask/bin section the checker consumed and
        // fail without PIX rows.
        std::cout << "R5MASK 1 " << geo.frame << " " << count << "\n";
        for (uint32_t i = 0; i < count; ++i)
            std::cout << masks[i].id << " " << masks[i].pip << " " << masks[i].main << "\n";
        for (uint32_t b = 0; b < numBins; ++b) {
            const uint32_t *bin = bins.data() + static_cast<size_t>(b) * kBinStride;
            std::cout << "BIN " << b / 2 << (b % 2 ? " main " : " pip ") << bin[0];
            for (uint32_t i = 1; i <= bin[0] && i <= kThreadGroupSize; ++i)
                std::cout << " " << bin[i];
            std::cout << "\n";
        }
        std::cout.flush();
        CloseHandle(fenceEvent);
        return 1;
    }

    // ---- Submission 2: diagnostic draws, one ExecuteIndirect per bin ----
    try {
        Check(allocator->Reset(), "Reset allocator");
        Check(list->Reset(allocator.Get(), nullptr), "Reset list");
        Transition(list.Get(), binsBuf.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
                   D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        Transition(list.Get(), argsBuf.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
                   D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
        Transition(list.Get(), countsBuf.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
                   D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
        ID3D12DescriptorHeap *heaps[] = {viewHeap.Get()};
        list->SetDescriptorHeaps(1, heaps);
        const float clearColor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        list->SetGraphicsRootSignature(graphicsRoot.Get());
        list->SetPipelineState(diagPso.Get());
        list->OMSetRenderTargets(1, &diagRtv, FALSE, nullptr);
        list->ClearRenderTargetView(diagRtv, clearColor, 0, nullptr);
        D3D12_VIEWPORT viewport{};
        viewport.TopLeftX = 0.0f;
        viewport.TopLeftY = 0.0f;
        viewport.Width = static_cast<float>(kDiagWidth);
        viewport.Height = static_cast<float>(numBins);
        viewport.MinDepth = 0.0f;
        viewport.MaxDepth = 1.0f;
        list->RSSetViewports(1, &viewport);
        D3D12_RECT scissor{0, 0, static_cast<LONG>(kDiagWidth), static_cast<LONG>(numBins)};
        list->RSSetScissorRects(1, &scissor);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        D3D12_INDEX_BUFFER_VIEW ibView{};
        ibView.BufferLocation = indexUp->GetGPUVirtualAddress();
        ibView.SizeInBytes = 6;
        ibView.Format = DXGI_FORMAT_R16_UINT;
        list->IASetIndexBuffer(&ibView);
        list->SetGraphicsRootDescriptorTable(1, binsSrvGpu);
        for (uint32_t b = 0; b < numBins; ++b) {
            if (omit && b == omitBin)
                continue; // Deliberate suppression: leaves this bin's pixels at zero.
            uint32_t consts[3] = {b, kDiagWidth, numBins};
            list->SetGraphicsRoot32BitConstants(0, 3, consts, 0);
            const uint64_t argOffset =
                static_cast<uint64_t>(b) * argsPerBin * sizeof(DrawIndexedArgs);
            const uint64_t countOffset = static_cast<uint64_t>(b) * sizeof(uint32_t);
            list->ExecuteIndirect(indirectSig.Get(), kThreadGroupSize, argsBuf.Get(), argOffset,
                                  countsBuf.Get(), countOffset);
        }
        Transition(list.Get(), diagTarget.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET,
                   D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = texRead.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint = texFootprint;
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = diagTarget.Get();
        src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        src.SubresourceIndex = 0;
        list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
        Check(list->Close(), "Close draw list");
        ID3D12CommandList *drawLists[] = {list.Get()};
        cmdQueue->ExecuteCommandLists(1, drawLists);
        Retire(cmdQueue.Get(), fence.Get(), device.Get(), fenceEvent, 2);
    } catch (const std::exception &e) {
        CloseHandle(fenceEvent);
        Fail(e.what());
        return 1;
    }
    try {
        debugBad = DrainInfoQueue(queue.Get());
    } catch (const std::exception &e) {
        CloseHandle(fenceEvent);
        Fail(e.what());
        return 1;
    }
    CloseHandle(fenceEvent);

    // ---- Pixel readback and full validation (active and unused slots) ----
    std::vector<uint32_t> pixels(static_cast<size_t>(numBins) * kThreadGroupSize, 0);
    try {
        void *mapped = nullptr;
        D3D12_RANGE read{static_cast<SIZE_T>(texFootprint.Offset),
                         static_cast<SIZE_T>(texFootprint.Offset + texTotal)};
        Check(texRead->Map(0, &read, &mapped), "map texture readback");
        const uint8_t *base = static_cast<const uint8_t *>(mapped) + texFootprint.Offset;
        for (uint32_t b = 0; b < numBins; ++b) {
            const uint8_t *row = base + static_cast<size_t>(b) * texFootprint.Footprint.RowPitch;
            for (uint32_t s = 0; s < kThreadGroupSize; ++s) {
                uint32_t value = 0;
                std::memcpy(&value, row + static_cast<size_t>(s) * sizeof(uint32_t),
                            sizeof(value));
                pixels[static_cast<size_t>(b) * kThreadGroupSize + s] = value;
            }
        }
        texRead->Unmap(0, nullptr);
    } catch (const std::exception &e) {
        Fail(e.what());
        return 1;
    }
    for (uint32_t b = 0; b < numBins && ok; ++b) {
        const uint32_t *bin = bins.data() + static_cast<size_t>(b) * kBinStride;
        for (uint32_t s = 0; s < kThreadGroupSize; ++s) {
            const uint32_t actual = pixels[static_cast<size_t>(b) * kThreadGroupSize + s];
            const uint32_t want = (s < bin[0]) ? bin[1 + s] : 0;
            if (actual != want) {
                check(false, "bin " + std::to_string(b) + " slot " + std::to_string(s) +
                                  ": pixel " + std::to_string(actual) + " != expected " +
                                  std::to_string(want));
                break;
            }
        }
    }
    if (debugBad) {
        Fail("D3D12 debug layer reported errors; failing");
        return 1;
    }
    std::cerr << "visibility12: debug layer: clean; writing R5MASK for frame " << geo.frame
              << "\n";

    std::cout << "R5MASK 1 " << geo.frame << " " << count << "\n";
    for (uint32_t i = 0; i < count; ++i)
        std::cout << masks[i].id << " " << masks[i].pip << " " << masks[i].main << "\n";
    for (uint32_t b = 0; b < numBins; ++b) {
        const uint32_t *bin = bins.data() + static_cast<size_t>(b) * kBinStride;
        std::cout << "BIN " << b / 2 << (b % 2 ? " main " : " pip ") << bin[0];
        for (uint32_t i = 1; i <= bin[0] && i <= kThreadGroupSize; ++i)
            std::cout << " " << bin[i];
        std::cout << "\n";
    }
    for (uint32_t b = 0; b < numBins; ++b) {
        const uint32_t *bin = bins.data() + static_cast<size_t>(b) * kBinStride;
        std::cout << "PIX " << b / 2 << (b % 2 ? " main " : " pip ") << bin[0];
        for (uint32_t s = 0; s < bin[0] && s < kThreadGroupSize; ++s)
            std::cout << " " << pixels[static_cast<size_t>(b) * kThreadGroupSize + s];
        std::cout << "\n";
    }
    std::cout.flush();
    if (!std::cout) {
        Fail("cannot write the mask to stdout");
        return 1;
    }
    if (!ok) {
        Fail("GPU readback mismatch (see errors above); failing");
        return 1;
    }
    return 0;
}

} // namespace

int wmain(int argc, wchar_t **argv) {
    if (argc != 4 && argc != 5) {
        std::cerr << "usage: visibility12 geometry.bin cull.hlsl indirect.hlsl [--omit]\n";
        return 1;
    }
    bool omit = false;
    if (argc == 5) {
        if (std::wstring(argv[4]) != L"--omit") {
            std::cerr << "usage: visibility12 geometry.bin cull.hlsl indirect.hlsl [--omit]\n";
            return 1;
        }
        omit = true;
    }
    try {
        return Run(argv[1], argv[2], argv[3], omit);
    } catch (const std::exception &e) {
        Fail(e.what());
        return 1;
    }
}
