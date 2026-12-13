#include "indirect12.h"

#include <d3dcompiler.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <stdexcept>

using Microsoft::WRL::ComPtr;

namespace frozen
{
namespace
{
void require(bool ok, const char* text) { if (!ok) throw std::runtime_error(text); }
void check(HRESULT hr, const char* text) { if (FAILED(hr)) throw std::runtime_error(std::string(text) + " HRESULT " + std::to_string(static_cast<unsigned long>(hr))); }
void fail(const std::string& what) { throw std::runtime_error("indirect slots: " + what); }

// Host mirrors of the HLSL kernel structs. Sizes must match the shader and
// the ExecuteIndirect stride exactly.
struct CullLeaf { std::uint32_t id; float boxMin[3]; float boxMax[3]; };
struct CullArgs { std::uint32_t indexCount; std::uint32_t instanceCount; std::uint32_t startIndex; std::int32_t baseVertex; std::uint32_t startInstance; };
struct CullOut { CullArgs args; std::uint32_t visible; std::uint32_t id; };
struct CullConstants { float view[16]; float proj[16]; std::uint32_t count; std::uint32_t pad[3]; };
static_assert(sizeof(CullLeaf) == kIndirectLeafStride, "leaf row must stay 28 bytes");
static_assert(sizeof(CullArgs) == kIndirectArgsStride, "args row must stay 20 bytes");
static_assert(sizeof(CullOut) == kIndirectOutStride, "output row must stay 28 bytes");
static_assert(sizeof(CullConstants) == 144, "constant upload must stay 144 bytes");

// Cull kernel for one --indirect view. The frustum math mirrors
// tools/renderer_research/visibility/cull.hlsl exactly: row-major X-Ray
// row-vector matrices (v' = v * M, translation in _41.._43), all eight box
// corners through view then projection in binary32 into homogeneous D3D clip
// space (-w <= x <= w, -w <= y <= w, 0 <= z <= w). The per-plane maximum
// inside distance must reach -0.0001 absolute clip units. Do not tune this
// tolerance after observing GPU output (decision 0017).
const char kCullHlsl[] = R"(cbuffer Camera : register(b0)
{
    row_major float4x4 gView;
    row_major float4x4 gProj;
    uint gCount;
    uint3 gPad;
};
struct LeafInput
{
    uint id;
    float3 boxMin;
    float3 boxMax;
};
struct ArgsInput
{
    uint indexCount;
    uint instanceCount;
    uint startIndex;
    int baseVertex;
    uint startInstance;
};
struct OutRow
{
    ArgsInput args;
    uint visible;
    uint id;
};
StructuredBuffer<LeafInput> gLeaves : register(t0);
StructuredBuffer<ArgsInput> gArgs : register(t1);
RWStructuredBuffer<OutRow> gOut : register(u0);
static const float kTolerance = 0.0001f;
bool BoxVisible(float3 boxMin, float3 boxMax,
                row_major float4x4 view, row_major float4x4 proj)
{
    float best[6];
    for (uint init = 0; init < 6; ++init)
        best[init] = -3.402823466e+38f;
    for (uint corner = 0; corner < 8; ++corner)
    {
        float3 p = float3((corner & 1) ? boxMax.x : boxMin.x,
                          (corner & 2) ? boxMax.y : boxMin.y,
                          (corner & 4) ? boxMax.z : boxMin.z);
        float4 v = mul(mul(float4(p, 1.0f), view), proj);
        float dist[6];
        dist[0] = v.x + v.w;
        dist[1] = v.w - v.x;
        dist[2] = v.y + v.w;
        dist[3] = v.w - v.y;
        dist[4] = v.z;
        dist[5] = v.w - v.z;
        for (uint plane = 0; plane < 6; ++plane)
            best[plane] = max(best[plane], dist[plane]);
    }
    for (uint plane = 0; plane < 6; ++plane)
    {
        if (best[plane] < -kTolerance)
            return false;
    }
    return true;
}
[numthreads(64, 1, 1)]
void CSMain(uint3 dispatchId : SV_DispatchThreadID)
{
    uint i = dispatchId.x;
    if (i >= gCount)
        return;
    LeafInput leaf = gLeaves[i];
    ArgsInput args = gArgs[i];
    OutRow result;
    if (BoxVisible(leaf.boxMin, leaf.boxMax, gView, gProj))
    {
        result.args = args;
        result.visible = args.indexCount != 0 ? 1u : 0u;
    }
    else
    {
        result.args.indexCount = 0;
        result.args.instanceCount = 0;
        result.args.startIndex = 0;
        result.args.baseVertex = 0;
        result.args.startInstance = 0;
        result.visible = 0;
    }
    result.id = leaf.id;
    gOut[i] = result;
}
)";

bool digit(char c) { return c >= '0' && c <= '9'; }

// uint32 decimal: digits only, range-checked.
std::uint32_t uint_token(const std::string& token, const std::string& where)
{
    if (token.empty()) fail(where + ": empty integer");
    for (char c : token) if (!digit(c)) fail(where + ": invalid integer '" + token + "'");
    char* end = nullptr;
    const unsigned long value = std::strtoul(token.c_str(), &end, 10);
    if (!end || *end || value > UINT32_MAX) fail(where + ": integer out of range '" + token + "'");
    return static_cast<std::uint32_t>(value);
}

// binary32 decimal: optional '-', digits with optional '.', optional
// exponent. The charset rejects hex, nan and inf; strtof plus isfinite
// rejects overflow. Denormals stay accepted: they are finite.
float float_token(const std::string& token, const std::string& where)
{
    if (token.empty()) fail(where + ": empty float");
    std::size_t i = 0;
    if (token[i] == '-') ++i;
    bool digits = false;
    while (i < token.size() && digit(token[i])) { ++i; digits = true; }
    if (i < token.size() && token[i] == '.') { ++i; while (i < token.size() && digit(token[i])) { ++i; digits = true; } }
    if (!digits) fail(where + ": invalid float '" + token + "'");
    if (i < token.size() && (token[i] == 'e' || token[i] == 'E'))
    {
        ++i;
        if (i < token.size() && (token[i] == '+' || token[i] == '-')) ++i;
        bool exponent = false;
        while (i < token.size() && digit(token[i])) { ++i; exponent = true; }
        if (!exponent) fail(where + ": invalid float '" + token + "'");
    }
    if (i != token.size()) fail(where + ": invalid float '" + token + "'");
    char* end = nullptr;
    const float value = std::strtof(token.c_str(), &end);
    if (!end || *end || !std::isfinite(value)) fail(where + ": non-finite float '" + token + "'");
    return value;
}

std::vector<std::string> split_fields(const std::string& line, const std::string& where)
{
    std::vector<std::string> fields;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= line.size(); ++i)
        if (i == line.size() || line[i] == ' ')
        {
            if (i == start) fail(where + ": empty field");
            fields.push_back(line.substr(start, i - start));
            start = i + 1;
        }
    return fields;
}

void transition(ID3D12GraphicsCommandList* list, ID3D12Resource* resource,
    D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
    if (before == after) return;
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = resource;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = before;
    barrier.Transition.StateAfter = after;
    list->ResourceBarrier(1, &barrier);
}

void uav_barrier(ID3D12GraphicsCommandList* list, ID3D12Resource* resource)
{
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.UAV.pResource = resource;
    list->ResourceBarrier(1, &barrier);
}

ComPtr<ID3D12Resource> make_buffer(ID3D12Device* device, std::uint64_t size,
    D3D12_HEAP_TYPE heapType, D3D12_RESOURCE_STATES state, const char* what)
{
    require(device && size, "invalid buffer request");
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = heapType; heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER; desc.Width = size;
    desc.Height = 1; desc.DepthOrArraySize = 1; desc.MipLevels = 1;
    desc.SampleDesc.Count = 1; desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (heapType == D3D12_HEAP_TYPE_DEFAULT)
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    ComPtr<ID3D12Resource> buffer;
    check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
        state, nullptr, IID_PPV_ARGS(&buffer)), what);
    return buffer;
}

ComPtr<ID3D12Resource> upload_buffer(ID3D12Device* device, const void* data,
    std::size_t size, const char* what)
{
    auto buffer = make_buffer(device, size, D3D12_HEAP_TYPE_UPLOAD,
        D3D12_RESOURCE_STATE_GENERIC_READ, what);
    void* mapped = nullptr;
    D3D12_RANGE noRead{0, 0};
    check(buffer->Map(0, &noRead, &mapped), what);
    std::memcpy(mapped, data, size);
    buffer->Unmap(0, nullptr);
    return buffer;
}
}

IndirectFile parse_indirect(const std::string& text)
{
    for (char c : text)
        if (c != '\n' && c != '\r' && (c < 0x20 || c > 0x7E)) fail("non-ASCII byte in manifest");
    if (text.find('\0') != std::string::npos) fail("NUL byte in manifest");
    std::vector<std::string> lines;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= text.size(); ++i)
        if (i == text.size() || text[i] == '\n')
        {
            std::string line = text.substr(start, i - start);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            else if (line.find('\r') != std::string::npos) fail("stray carriage return");
            lines.push_back(std::move(line));
            start = i + 1;
        }
    if (lines.empty() || !lines.back().empty()) fail("manifest must end with a single newline");
    lines.pop_back();
    if (lines.size() < 3) fail("manifest needs a header, a view row and a projection row");
    const auto header = split_fields(lines[0], "line 1");
    if (header.size() != 4 || header[0] != "R5SLOTS" || header[1] != "1")
        fail("line 1: expected 'R5SLOTS 1 <frame> <count>'");
    IndirectFile file;
    file.frame = uint_token(header[2], "line 1 frame");
    const std::uint32_t count = uint_token(header[3], "line 1 count");
    // The frozen12 command line accepts at most eight archives, so a manifest
    // can never request more draws than that. Zero requests prove nothing.
    if (!count || count > 8) fail("line 1: count must be in 1..8");
    if (lines.size() != 3 + count) fail("line 1: count does not match the row tally");
    const auto view = split_fields(lines[1], "line 2");
    if (view.size() != 16) fail("line 2: view row needs 16 floats");
    for (std::size_t i = 0; i < 16; ++i) file.view[i] = float_token(view[i], "line 2");
    const auto proj = split_fields(lines[2], "line 2");
    if (proj.size() != 16) fail("line 3: projection row needs 16 floats");
    for (std::size_t i = 0; i < 16; ++i) file.proj[i] = float_token(proj[i], "line 3");
    for (std::uint32_t r = 0; r < count; ++r)
    {
        const std::string where = "line " + std::to_string(4 + r);
        const auto fields = split_fields(lines[3 + r], where);
        if (fields.size() != 8) fail(where + ": row needs '<ordinal> <leaf> <min*3> <max*3>'");
        IndirectRow row;
        row.ordinal = uint_token(fields[0], where + " ordinal");
        row.leaf = uint_token(fields[1], where + " leaf");
        if (!row.leaf) fail(where + ": leaf id must be nonzero");
        for (int i = 0; i < 3; ++i) row.boxMin[i] = float_token(fields[2 + i], where + " bounds");
        for (int i = 0; i < 3; ++i) row.boxMax[i] = float_token(fields[5 + i], where + " bounds");
        for (int i = 0; i < 3; ++i)
            if (!(row.boxMin[i] <= row.boxMax[i])) fail(where + ": unordered bounds");
        if (r && row.ordinal != file.rows.front().ordinal + r)
            fail(where + ": ordinals must be one contiguous range");
        if (std::uint64_t(file.rows.empty() ? row.ordinal : file.rows.front().ordinal) + r > UINT32_MAX)
            fail(where + ": ordinal out of range");
        file.rows.push_back(row);
    }
    return file;
}

std::vector<int> match_indirect(const IndirectFile& file, std::uint32_t frame,
    const std::vector<std::uint32_t>& ordinals)
{
    if (file.frame != frame)
        fail("frame " + std::to_string(file.frame) + " does not match archive frame " + std::to_string(frame));
    if (ordinals.size() != file.rows.size()) fail("indirect slots must cover the entire range");
    if (ordinals.empty()) fail("no archived draws to match");
    std::vector<int> rowOfDraw(ordinals.size(), -1);
    for (std::size_t r = 0; r < file.rows.size(); ++r)
    {
        if (ordinals[r] != file.rows[r].ordinal)
            fail("wrong archived draw at row " + std::to_string(r));
        rowOfDraw[r] = static_cast<int>(r);
    }
    return rowOfDraw;
}

void check_indirect_rows(const std::vector<IndirectExpect>& expect,
    const unsigned char* bytes, std::size_t size)
{
    require(!expect.empty(), "indirect slots: no requested draws to validate");
    if (!bytes && size) fail("null read-back");
    if (size != expect.size() * kIndirectOutStride)
        fail("read-back size " + std::to_string(size) + " does not cover " +
            std::to_string(expect.size()) + " rows");
    for (std::size_t r = 0; r < expect.size(); ++r)
    {
        const std::string where = "row " + std::to_string(r) +
            " ordinal " + std::to_string(expect[r].ordinal);
        CullOut row{};
        std::memcpy(&row, bytes + r * kIndirectOutStride, sizeof(row));
        if (row.id != expect[r].leaf)
            fail(where + ": id echo " + std::to_string(row.id) +
                " does not match leaf " + std::to_string(expect[r].leaf));
        if (row.visible != (expect[r].indexCount ? 1u : 0u))
            fail(where + ": requested draw is not visible");
        const std::uint32_t actual[] = {row.args.indexCount, row.args.instanceCount,
            row.args.startIndex, std::uint32_t(row.args.baseVertex), row.args.startInstance};
        const std::uint32_t wanted[] = {expect[r].indexCount, expect[r].instanceCount,
            expect[r].startIndex, std::uint32_t(expect[r].baseVertex), expect[r].startInstance};
        const char* names[] = {"index count", "instance count", "start index", "base vertex", "start instance"};
        for (int i = 0; i < 5; ++i)
            if (actual[i] != wanted[i])
                fail(where + ": " + names[i] + " " + std::to_string(actual[i]) +
                    " does not match archived " + std::to_string(wanted[i]));
    }
}

std::string read_ascii(const wchar_t* path)
{
    FILE* raw = nullptr;
    if (!path || _wfopen_s(&raw, path, L"rb") || !raw)
        throw std::runtime_error("indirect slots: cannot open manifest file");
    struct Closer { FILE* f; ~Closer() { if (f) std::fclose(f); } } closer{raw};
    if (std::fseek(raw, 0, SEEK_END)) throw std::runtime_error("indirect slots: cannot size manifest file");
    const long size = std::ftell(raw);
    if (size < 0 || std::uint64_t(size) > (std::uint64_t(1) << 20))
        throw std::runtime_error("indirect slots: manifest file too large");
    if (std::fseek(raw, 0, SEEK_SET)) throw std::runtime_error("indirect slots: cannot rewind manifest file");
    std::string text(std::size_t(size), '\0');
    if (!text.empty() && std::fread(&text[0], 1, text.size(), raw) != text.size())
        throw std::runtime_error("indirect slots: truncated manifest file");
    return text;
}

ComPtr<ID3DBlob> compile_indirect_cull()
{
    ComPtr<ID3DBlob> code, errors;
    const HRESULT hr = D3DCompile(kCullHlsl, std::strlen(kCullHlsl), "indirect12_cull",
        nullptr, nullptr, "CSMain", "cs_5_0", D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &errors);
    if (errors && errors->GetBufferSize())
    {
        const auto* text = static_cast<const char*>(errors->GetBufferPointer());
        std::cerr << "indirect slots: shader compiler output:\n"
            << std::string(text, text + errors->GetBufferSize());
        if (!SUCCEEDED(hr)) std::cerr << '\n';
    }
    check(hr, "compile indirect cull kernel");
    require(code && code->GetBufferSize(), "cull compiler produced no bytecode");
    return code;
}

ComPtr<ID3D12CommandSignature> make_indirect_signature(
    ID3D12Device* device)
{
    require(device, "indirect slots: missing device");
    D3D12_INDIRECT_ARGUMENT_DESC arg{};
    arg.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
    D3D12_COMMAND_SIGNATURE_DESC desc{};
    desc.ByteStride = static_cast<UINT>(kIndirectOutStride);
    desc.NumArgumentDescs = 1;
    desc.pArgumentDescs = &arg;
    ComPtr<ID3D12CommandSignature> signature;
    check(device->CreateCommandSignature(&desc, nullptr, IID_PPV_ARGS(&signature)),
        "create indirect command signature");
    return signature;
}

IndirectState::IndirectState(ID3D12Device* device, ID3D12GraphicsCommandList* list,
    const IndirectFile& file, const std::vector<IndirectExpect>& expect, ID3DBlob* cullCode)
    : file_(file), expect_(expect)
{
    require(device && list && cullCode, "indirect slots: missing cull resources");
    require(expect_.size() == file_.rows.size() && !expect_.empty(),
        "indirect slots: expected arguments must cover every requested row");
    const std::size_t n = file_.rows.size();
    outBytes_ = n * kIndirectOutStride;
    std::cout << "indirect draws=" << n << " frame=" << file_.frame << '\n';
    std::vector<CullLeaf> leaves(n);
    std::vector<CullArgs> args(n);
    for (std::size_t i = 0; i < n; ++i)
    {
        leaves[i].id = file_.rows[i].leaf;
        std::memcpy(leaves[i].boxMin, file_.rows[i].boxMin, sizeof(leaves[i].boxMin));
        std::memcpy(leaves[i].boxMax, file_.rows[i].boxMax, sizeof(leaves[i].boxMax));
        args[i].indexCount = expect_[i].indexCount;
        args[i].instanceCount = expect_[i].instanceCount;
        args[i].startIndex = expect_[i].startIndex;
        args[i].baseVertex = expect_[i].baseVertex;
        args[i].startInstance = expect_[i].startInstance;
    }
    CullConstants constants{};
    std::memcpy(constants.view, file_.view, sizeof(constants.view));
    std::memcpy(constants.proj, file_.proj, sizeof(constants.proj));
    constants.count = static_cast<std::uint32_t>(n);
    // A CBV range must cover a multiple of 256 bytes; pad the 144-byte upload.
    unsigned char paddedConstants[256] = {};
    static_assert(sizeof(paddedConstants) > sizeof(constants), "constant padding must grow the upload");
    std::memcpy(paddedConstants, &constants, sizeof(constants));
    // Inputs live in upload heaps; the kernel output needs UAV writes, so it
    // lives in a default heap pre-filled with the 0xFFFFFFFF sentinel. Any
    // row the kernel fails to overwrite fails validation instead of reading
    // as invisible.
    auto leavesBuf = upload_buffer(device, leaves.data(), n * sizeof(leaves[0]), "create cull leaves");
    auto argsBuf = upload_buffer(device, args.data(), n * sizeof(args[0]), "create cull args");
    auto constantsBuf = upload_buffer(device, paddedConstants, sizeof(paddedConstants), "create cull constants");
    std::vector<unsigned char> sentinel(outBytes_, 0xFF);
    auto staging = upload_buffer(device, sentinel.data(), sentinel.size(), "create cull sentinel");
    out_ = make_buffer(device, outBytes_, D3D12_HEAP_TYPE_DEFAULT,
        D3D12_RESOURCE_STATE_COMMON, "create cull output");
    readback_ = make_buffer(device, outBytes_, D3D12_HEAP_TYPE_READBACK,
        D3D12_RESOURCE_STATE_COPY_DEST, "create cull read-back");
    list->CopyBufferRegion(out_.Get(), 0, staging.Get(), 0, outBytes_);
    transition(list, out_.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    D3D12_ROOT_PARAMETER params[3]{};
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    params[0].Descriptor.ShaderRegister = 0;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_DESCRIPTOR_RANGE srvRange{};
    srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srvRange.NumDescriptors = 2;
    srvRange.BaseShaderRegister = 0;
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1;
    params[1].DescriptorTable.pDescriptorRanges = &srvRange;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_DESCRIPTOR_RANGE uavRange{};
    uavRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    uavRange.NumDescriptors = 1;
    uavRange.BaseShaderRegister = 0;
    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[2].DescriptorTable.NumDescriptorRanges = 1;
    params[2].DescriptorTable.pDescriptorRanges = &uavRange;
    params[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    D3D12_ROOT_SIGNATURE_DESC rootDesc{};
    rootDesc.NumParameters = 3;
    rootDesc.pParameters = params;
    ComPtr<ID3DBlob> rootBlob, rootErrors;
    check(D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1,
        &rootBlob, &rootErrors), "serialize cull root signature");
    check(device->CreateRootSignature(0, rootBlob->GetBufferPointer(),
        rootBlob->GetBufferSize(), IID_PPV_ARGS(&computeRoot_)), "create cull root signature");
    D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
    heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heapDesc.NumDescriptors = 3;
    heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    check(device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&heap_)), "create cull view heap");
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE cpu = heap_->GetCPUDescriptorHandleForHeapStart();
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = DXGI_FORMAT_UNKNOWN;
    srv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Buffer.FirstElement = 0;
    srv.Buffer.NumElements = static_cast<UINT>(n);
    srv.Buffer.StructureByteStride = static_cast<UINT>(sizeof(CullLeaf));
    device->CreateShaderResourceView(leavesBuf.Get(), &srv, cpu);
    cpu.ptr += step;
    srv.Buffer.StructureByteStride = static_cast<UINT>(sizeof(CullArgs));
    device->CreateShaderResourceView(argsBuf.Get(), &srv, cpu);
    cpu.ptr += step;
    D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
    uav.Format = DXGI_FORMAT_UNKNOWN;
    uav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    uav.Buffer.FirstElement = 0;
    uav.Buffer.NumElements = static_cast<UINT>(n);
    uav.Buffer.StructureByteStride = static_cast<UINT>(sizeof(CullOut));
    device->CreateUnorderedAccessView(out_.Get(), nullptr, &uav, cpu);
    D3D12_COMPUTE_PIPELINE_STATE_DESC psoDesc{};
    psoDesc.pRootSignature = computeRoot_.Get();
    psoDesc.CS.pShaderBytecode = cullCode->GetBufferPointer();
    psoDesc.CS.BytecodeLength = cullCode->GetBufferSize();
    check(device->CreateComputePipelineState(&psoDesc, IID_PPV_ARGS(&pso_)), "create cull PSO");
    D3D12_GPU_DESCRIPTOR_HANDLE gpu = heap_->GetGPUDescriptorHandleForHeapStart();
    list->SetComputeRootSignature(computeRoot_.Get());
    list->SetPipelineState(pso_.Get());
    ID3D12DescriptorHeap* heaps[] = {heap_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootConstantBufferView(0, constantsBuf->GetGPUVirtualAddress());
    list->SetComputeRootDescriptorTable(1, gpu);
    gpu.ptr += 2 * step;
    list->SetComputeRootDescriptorTable(2, gpu);
    list->Dispatch(static_cast<UINT>((n + 63) / 64), 1, 1);
    // The ExecuteIndirect calls that follow consume the kernel output, so
    // order the UAV writes before the state transition explicitly.
    uav_barrier(list, out_.Get());
    transition(list, out_.Get(),
        D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
    keep_.push_back(std::move(leavesBuf));
    keep_.push_back(std::move(argsBuf));
    keep_.push_back(std::move(constantsBuf));
    keep_.push_back(std::move(staging));
    keep_.push_back(out_);
    keep_.push_back(readback_);
}

void IndirectState::execute(ID3D12GraphicsCommandList* list, std::size_t row,
    ID3D12CommandSignature* signature)
{
    require(list && signature, "indirect slots: missing execute resources");
    require(row < expect_.size(), "indirect slots: row out of range");
    // The caller binds the draw's original graphics state first; this keeps
    // the original state boundary. The adjacent visibility word is a GPU
    // count, so even the omission control uses the same indirect call.
    list->ExecuteIndirect(signature, 1, out_.Get(),
        static_cast<UINT64>(row * kIndirectOutStride), out_.Get(),
        static_cast<UINT64>(row * kIndirectOutStride + offsetof(CullOut, visible)));
}

void IndirectState::finish(ID3D12GraphicsCommandList* list)
{
    require(list, "indirect slots: missing command list");
    transition(list, out_.Get(),
        D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(readback_.Get(), 0, out_.Get(), 0, outBytes_);
}

void IndirectState::validate() const
{
    require(readback_ && outBytes_, "indirect slots: nothing to validate");
    unsigned char* mapped = nullptr;
    D3D12_RANGE range{0, static_cast<SIZE_T>(outBytes_)};
    check(readback_->Map(0, &range, reinterpret_cast<void**>(&mapped)), "map indirect read-back");
    check_indirect_rows(expect_, mapped, outBytes_);
    for (std::size_t r = 0; r < expect_.size(); ++r)
        std::cout << "indirect row=" << r << " ordinal=" << expect_[r].ordinal
            << " leaf=" << expect_[r].leaf << " visible=" << (expect_[r].indexCount ? 1 : 0) << " index_count=" << expect_[r].indexCount
            << " start=" << expect_[r].startIndex << " base=" << expect_[r].baseVertex << '\n';
    D3D12_RANGE noWrite{0, 0};
    readback_->Unmap(0, &noWrite);
}

} // namespace frozen
