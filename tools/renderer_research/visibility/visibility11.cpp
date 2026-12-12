// visibility11: hardware D3D11 compute frustum culler for Phase 4 static
// visibility research (Windows x64, C++17).
//
// Usage: visibility11 geometry.bin cull.hlsl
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
// thread per leaf over both cameras. The GPU generates every output ID and
// both mask bits: the output buffer is pre-filled with a 0xFFFFFFFF
// sentinel per word, never with expected bits, and any entry the shader did
// not overwrite fails the run.
//
// Stdout is the ASCII mask consumed by tools/renderer_research/overlap/
// compute.py: a header line "R5MASK 1 <frame> <count>" followed by one
// "<id> <pip 0/1> <main 0/1>" line per leaf in input order, then two BIN lines per group.
// Every other
// message (adapter, debug-layer status, progress, errors) goes to stderr.
// Exit code is 0 only on full success; any failure, including any D3D11
// debug-layer error or corruption message, exits nonzero.
//
// Hardware and debug discipline (decision 0017: never tune the comparison
// after observing GPU output, and never hide a GPU/runtime fault behind a
// silent fallback): the device must be a hardware D3D11 device created with
// D3D11_CREATE_DEVICE_DEBUG, the info queue is mandatory, and the run fails
// when the debug layer is unavailable or reports an error/corruption.

#include "geometry.h"

#include <windows.h>

#include <d3d11.h>
#include <d3d11sdklayers.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

using Microsoft::WRL::ComPtr;

constexpr uint32_t kMaxLeaves = 65535;      // Upper dispatch bound; larger inputs are rejected.
constexpr uint32_t kThreadGroupSize = 64;   // Must match [numthreads(64,1,1)] in cull.hlsl.
constexpr uint32_t kSentinel = 0xFFFFFFFFu; // Output fill; any surviving word fails the run.
static_assert(sizeof(float) == 4, "binary32 floats required");

// Input row mirrored from the packed blob: uint32 ID + six binary32 bounds.
// 28 bytes with 4-byte alignment, matching LeafInput in cull.hlsl.
struct InputLeaf {
    uint32_t id;
    float bounds[6];
};
static_assert(sizeof(InputLeaf) == 28, "input row must stay 28 bytes");
static_assert(alignof(InputLeaf) <= 4, "input rows must pack without padding");

// Output row mirrored from MaskOutput in cull.hlsl. The GPU writes all
// three words; the host pre-fills them with kSentinel.
struct OutputMask {
    uint32_t id;
    uint32_t pip;
    uint32_t main;
};
static_assert(sizeof(OutputMask) == 12, "output row must stay 12 bytes");

// Constant buffer mirrored from cbuffer Camera in cull.hlsl (row-major
// matrices passed through in blob order, then the leaf count).
struct CameraConstants {
    float pipView[16];
    float pipProj[16];
    float mainView[16];
    float mainProj[16];
    uint32_t count;
    uint32_t pad[3];
};
static_assert(sizeof(CameraConstants) == 272, "constant buffer must stay 272 bytes");
static_assert(sizeof(CameraConstants) % 16 == 0, "constant buffer must be 16-byte sized");

void Fail(const std::string &message) {
    std::cerr << "visibility11: error: " << message << "\n";
}

// Drain the D3D11 info queue: warnings are diagnostics, while any
// error/corruption message fails the run. Returns true when an
// error/corruption was observed.
bool DrainInfoQueue(ID3D11InfoQueue *queue) {
    bool bad = false;
    const UINT64 total = queue->GetNumStoredMessagesAllowedByRetrievalFilter();
    for (UINT64 i = 0; i < total; ++i) {
        SIZE_T size = 0;
        if (FAILED(queue->GetMessage(i, nullptr, &size)))
            throw std::runtime_error("cannot query debug message size");
        std::vector<char> bytes(size);
        auto *msg = reinterpret_cast<D3D11_MESSAGE *>(bytes.data());
        if (FAILED(queue->GetMessage(i, msg, &size)))
            throw std::runtime_error("cannot read debug message");
        const char *text = msg->pDescription ? msg->pDescription : "(no description)";
        if (msg->Severity == D3D11_MESSAGE_SEVERITY_CORRUPTION ||
            msg->Severity == D3D11_MESSAGE_SEVERITY_ERROR) {
            std::cerr << "visibility11: D3D11 debug error: " << text << "\n";
            bad = true;
        } else if (msg->Severity == D3D11_MESSAGE_SEVERITY_WARNING) {
            std::cerr << "visibility11: D3D11 debug warning: " << text << "\n";
        }
    }
    queue->ClearStoredMessages();
    return bad;
}

ComPtr<ID3DBlob> CompileShader(const wchar_t *path) {
    ComPtr<ID3DBlob> code, errors;
    const HRESULT hr = D3DCompileFromFile(
        path, nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "CSMain",
        "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &errors);
    if (errors && errors->GetBufferSize() > 0) {
        const auto *text = static_cast<const char *>(errors->GetBufferPointer());
        std::cerr << "visibility11: shader compiler output:\n"
                  << std::string(text, text + errors->GetBufferSize());
        if (!SUCCEEDED(hr))
            std::cerr << "\n";
    }
    if (FAILED(hr))
        throw std::runtime_error("shader compilation failed");
    if (!code || code->GetBufferSize() == 0)
        throw std::runtime_error("shader compiler produced no bytecode");
    return code;
}

ComPtr<ID3D11Buffer> MakeBuffer(ID3D11Device *device, const D3D11_BUFFER_DESC &desc,
                                const void *initial, const char *what) {
    D3D11_SUBRESOURCE_DATA data{};
    data.pSysMem = initial;
    ComPtr<ID3D11Buffer> buffer;
    const HRESULT hr =
        device->CreateBuffer(&desc, initial ? &data : nullptr, &buffer);
    if (FAILED(hr))
        throw std::runtime_error(std::string("CreateBuffer failed for ") + what);
    return buffer;
}

int Run(const wchar_t *geometryPath, const wchar_t *shaderPath) {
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

    // Compile the shader before touching the GPU so a typo cannot be
    // mistaken for a device failure.
    ComPtr<ID3DBlob> bytecode;
    try {
        bytecode = CompileShader(shaderPath);
    } catch (const std::exception &e) {
        Fail(e.what());
        return 1;
    }

    // Mandatory hardware device with the debug layer; no WARP or
    // non-debug fallback (a silent fallback would launder hardware faults).
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL achieved{};
    static const D3D_FEATURE_LEVEL kLevels[] = {D3D_FEATURE_LEVEL_11_1,
                                                D3D_FEATURE_LEVEL_11_0};
    HRESULT hr = D3D11CreateDevice(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_DEBUG,
        kLevels, 2, D3D11_SDK_VERSION, &device, &achieved, &context);
    if (hr == DXGI_ERROR_SDK_COMPONENT_MISSING) {
        Fail("debug layer unavailable (HRESULT " +
             std::to_string(static_cast<unsigned long>(hr)) +
             "); install Windows Graphics Tools and retry");
        return 1;
    }
    if (FAILED(hr)) {
        Fail("hardware D3D11 debug device creation failed");
        return 1;
    }

    // Mandatory info queue plus an explicit adapter record for the log.
    ComPtr<ID3D11InfoQueue> queue;
    if (FAILED(device.As(&queue))) {
        Fail("debug info queue unavailable on the D3D11 device");
        return 1;
    }
    {
        ComPtr<IDXGIDevice> dxgiDevice;
        ComPtr<IDXGIAdapter> adapter;
        DXGI_ADAPTER_DESC desc{};
        if (FAILED(device.As(&dxgiDevice)) ||
            FAILED(dxgiDevice->GetAdapter(&adapter)) ||
            FAILED(adapter->GetDesc(&desc))) {
            Fail("cannot query the D3D11 adapter");
            return 1;
        }
        char name[128] = {};
        WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name),
                            nullptr, nullptr);
        std::cerr << "visibility11: adapter: " << name << "; debug layer: enabled"
                  << "; feature level: 0x" << std::hex
                  << static_cast<unsigned>(achieved) << std::dec << "\n";
    }
    queue->ClearStoredMessages();

    ComPtr<ID3D11ComputeShader> shader;
    if (FAILED(device->CreateComputeShader(bytecode->GetBufferPointer(),
                                           bytecode->GetBufferSize(), nullptr,
                                           &shader))) {
        Fail("CreateComputeShader failed");
        return 1;
    }

    // Upload the packed rows unchanged: ID followed by min-XYZ/max-XYZ.
    std::vector<InputLeaf> inputs(count);
    for (size_t i = 0; i < geo.leaves.size(); ++i) {
        inputs[i].id = geo.leaves[i].id;
        for (int j = 0; j < 6; ++j)
            inputs[i].bounds[j] = geo.leaves[i].bounds[j];
    }
    D3D11_BUFFER_DESC inDesc{};
    inDesc.ByteWidth = count * sizeof(InputLeaf);
    inDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    inDesc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    inDesc.StructureByteStride = sizeof(InputLeaf);
    ComPtr<ID3D11Buffer> input =
        MakeBuffer(device.Get(), inDesc, inputs.data(), "leaf input");
    D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
    srvDesc.Format = DXGI_FORMAT_UNKNOWN;
    srvDesc.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
    srvDesc.Buffer.NumElements = count;
    ComPtr<ID3D11ShaderResourceView> srv;
    if (FAILED(device->CreateShaderResourceView(input.Get(), &srvDesc, &srv))) {
        Fail("cannot create leaf input view");
        return 1;
    }

    // Output starts as pure sentinel: the GPU must overwrite ID and both
    // mask words, and any surviving sentinel fails the run below.
    std::vector<OutputMask> sentinel(count, {kSentinel, kSentinel, kSentinel});
    D3D11_BUFFER_DESC outDesc{};
    outDesc.ByteWidth = count * sizeof(OutputMask);
    outDesc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
    outDesc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    outDesc.StructureByteStride = sizeof(OutputMask);
    ComPtr<ID3D11Buffer> output =
        MakeBuffer(device.Get(), outDesc, sentinel.data(), "mask output");
    D3D11_UNORDERED_ACCESS_VIEW_DESC uavDesc{};
    uavDesc.Format = DXGI_FORMAT_UNKNOWN;
    uavDesc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
    uavDesc.Buffer.NumElements = count;
    ComPtr<ID3D11UnorderedAccessView> uav;
    if (FAILED(device->CreateUnorderedAccessView(output.Get(), &uavDesc, &uav))) {
        Fail("cannot create mask output view");
        return 1;
    }
    D3D11_BUFFER_DESC stageDesc = outDesc;
    stageDesc.Usage = D3D11_USAGE_STAGING;
    stageDesc.BindFlags = 0;
    stageDesc.MiscFlags = 0;
    stageDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Buffer> staging =
        MakeBuffer(device.Get(), stageDesc, nullptr, "mask staging");

    // Separate output for stable, per-view selection. Zero is never a
    // valid ID. Reserve one additional word for each bin's GPU count.
    const UINT groups = (count + kThreadGroupSize - 1) / kThreadGroupSize;
    constexpr UINT stride = kThreadGroupSize + 1;
    std::vector<uint32_t> bins(groups * 2 * stride, 0);
    for (size_t i = 0; i < bins.size(); i += stride)
        bins[i] = kSentinel;
    auto binDesc = outDesc;
    binDesc.StructureByteStride = sizeof(uint32_t);
    binDesc.ByteWidth = static_cast<UINT>(bins.size() * sizeof(uint32_t));
    auto binBuffer = MakeBuffer(device.Get(), binDesc, bins.data(), "fixed bins");
    uavDesc.Buffer.NumElements = static_cast<UINT>(bins.size());
    ComPtr<ID3D11UnorderedAccessView> binView;
    if (FAILED(device->CreateUnorderedAccessView(binBuffer.Get(), &uavDesc, &binView)))
        throw std::runtime_error("cannot create fixed bin view");
    stageDesc.ByteWidth = binDesc.ByteWidth;
    stageDesc.StructureByteStride = 0;
    auto binStaging = MakeBuffer(device.Get(), stageDesc, nullptr, "bin staging");

    CameraConstants constants{};
    for (int j = 0; j < 16; ++j) {
        constants.pipView[j] = geo.matrices[0][j];
        constants.pipProj[j] = geo.matrices[1][j];
        constants.mainView[j] = geo.matrices[2][j];
        constants.mainProj[j] = geo.matrices[3][j];
    }
    constants.count = count;
    D3D11_BUFFER_DESC cbDesc{};
    cbDesc.ByteWidth = sizeof(CameraConstants);
    cbDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    ComPtr<ID3D11Buffer> camera =
        MakeBuffer(device.Get(), cbDesc, &constants, "camera constants");

    std::cerr << "visibility11: culling " << count << " leaves from frame "
              << geo.frame << "\n";
    ID3D11Buffer *cb = camera.Get();
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, &cb);
    ID3D11ShaderResourceView *srvs[] = {srv.Get()};
    context->CSSetShaderResources(0, 1, srvs);
    ID3D11UnorderedAccessView *uavs[] = {uav.Get(), binView.Get()};
    context->CSSetUnorderedAccessViews(0, 2, uavs, nullptr);
    context->Dispatch(groups, 1, 1);

    // Detach the UAV before copying the output back to the CPU.
    ID3D11UnorderedAccessView *nullUav[] = {nullptr, nullptr};
    context->CSSetUnorderedAccessViews(0, 2, nullUav, nullptr);
    context->CopyResource(binStaging.Get(), binBuffer.Get());
    context->CopyResource(staging.Get(), output.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        Fail("cannot map the mask readback");
        return 1;
    }
    std::vector<OutputMask> masks(count);
    for (uint32_t i = 0; i < count; ++i) {
        const auto *row = reinterpret_cast<const OutputMask *>(
            static_cast<const char *>(mapped.pData) + i * sizeof(OutputMask));
        masks[i] = *row;
    }
    context->Unmap(staging.Get(), 0);

    if (FAILED(context->Map(binStaging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
        throw std::runtime_error("cannot map bin readback");
    std::memcpy(bins.data(), mapped.pData, binDesc.ByteWidth);
    context->Unmap(binStaging.Get(), 0);

    // Every row must carry the input ID, in input order, with real bits.
    for (uint32_t i = 0; i < count; ++i) {
        if (masks[i].id != inputs[i].id || masks[i].pip > 1 || masks[i].main > 1) {
            Fail("GPU output row " + std::to_string(i) + " is invalid " +
                 "(id/order mismatch or surviving sentinel); failing");
            context->ClearState();
            context->Flush();
            return 1;
        }
    }

    context->ClearState();
    context->Flush();
    bool debugBad = false;
    try {
        debugBad = DrainInfoQueue(queue.Get());
    } catch (const std::exception &e) {
        Fail(e.what());
        return 1;
    }
    if (debugBad) {
        Fail("D3D11 debug layer reported errors; failing");
        return 1;
    }
    std::cerr << "visibility11: debug layer: clean; writing R5MASK for frame "
              << geo.frame << "\n";

    std::cout << "R5MASK 1 " << geo.frame << " " << count << "\n";
    for (uint32_t i = 0; i < count; ++i)
        std::cout << masks[i].id << " " << masks[i].pip << " " << masks[i].main << "\n";
    for (UINT b = 0; b < groups * 2; ++b) {
        const auto *bin = bins.data() + b * stride;
        if (bin[0] > kThreadGroupSize)
            throw std::runtime_error("missing or overflowing bin");
        std::cout << "BIN " << b / 2 << (b % 2 ? " main " : " pip ") << bin[0];
        for (UINT i = 1; i <= kThreadGroupSize; ++i) {
            if ((bin[i] != 0) != (i <= bin[0]))
                throw std::runtime_error("unwritten ID or write past bin count");
            if (i <= bin[0])
                std::cout << " " << bin[i];
        }
        std::cout << "\n";
    }
    std::cout.flush();
    if (!std::cout) {
        Fail("cannot write the mask to stdout");
        return 1;
    }
    return 0;
}

} // namespace

int wmain(int argc, wchar_t **argv) {
    if (argc != 3) {
        std::cerr << "usage: visibility11 geometry.bin cull.hlsl\n";
        return 1;
    }
    try {
        return Run(argv[1], argv[2]);
    } catch (const std::exception &e) {
        Fail(e.what());
        return 1;
    }
}
