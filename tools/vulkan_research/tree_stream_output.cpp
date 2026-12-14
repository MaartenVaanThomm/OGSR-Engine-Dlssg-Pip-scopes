// Standalone D3D11 stream-output witness for the pinned VSTree.dxbc.
//
// Original R4 surface/foliage reference credits:
// - N4 M2 surface mode: Qwen4 35B-A3B UD-Q6_K_XL (Modal, T3 Code).
// - N4 M3 foliage mode: Qwen4 35B-A3B UD-Q6_K_XL (Modal, T3 Code).
// - N4 M4 atmosphere mode: Mistral Large 4 (T3 Code).
// - N4.2 static surface reference and DXBC extraction: GPT-6.3 Astra (Codex).
//
// Author: Amazon Ergo 1.0 (Bedrock US), model ID us.amazon.ergo-1.0,
// provider amazon-bedrock, 14 December 2026.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using Microsoft::WRL::ComPtr;

constexpr std::uint64_t kHeaderBytes = 16u * sizeof(float);
constexpr std::uint64_t kRecordBytes = 96u;
constexpr std::uint64_t kTreeVertexBytes = 32u;
constexpr std::uint64_t kInstanceBytes = 64u;
constexpr std::uint64_t kOutputVertexBytes = 4u * sizeof(float);

static_assert(kHeaderBytes == 64u);
static_assert(kTreeVertexBytes + kInstanceBytes == kRecordBytes);
static_assert(std::numeric_limits<float>::is_iec559 && sizeof(float) == 4u);
static_assert(std::endian::native == std::endian::little);

[[noreturn]] void fail(const std::string& message) {
    throw std::runtime_error(message);
}

void check(HRESULT hr, const char* operation) {
    if (FAILED(hr)) {
        std::ostringstream message;
        message << operation << " failed (HRESULT 0x" << std::hex << std::uppercase
                << std::setw(8) << std::setfill('0')
                << static_cast<unsigned long>(hr) << ')';
        fail(message.str());
    }
}

[[noreturn]] void failWin32(const char* operation) {
    const DWORD error = GetLastError();
    std::ostringstream message;
    message << operation << " failed (Win32 error " << error << ')';
    fail(message.str());
}

std::vector<std::byte> readFile(const wchar_t* path, const char* label) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) {
        fail(std::string("cannot open ") + label);
    }

    const std::streamoff end = stream.tellg();
    if (end < 0) {
        fail(std::string("cannot determine size of ") + label);
    }
    const auto size = static_cast<std::uint64_t>(end);
    if (size > static_cast<std::uint64_t>(
                   std::numeric_limits<std::streamsize>::max()) ||
        size > static_cast<std::uint64_t>(
                   std::numeric_limits<std::size_t>::max())) {
        fail(std::string("file is too large: ") + label);
    }

    std::vector<std::byte> data(static_cast<std::size_t>(size));
    stream.seekg(0, std::ios::beg);
    if (!data.empty()) {
        stream.read(reinterpret_cast<char*>(data.data()),
                    static_cast<std::streamsize>(data.size()));
        if (!stream) {
            fail(std::string("cannot read ") + label);
        }
    }
    return data;
}

class NewFile {
public:
    NewFile(const wchar_t* path, const std::byte* data, std::size_t size) {
        handle_ = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle_ == INVALID_HANDLE_VALUE) {
            failWin32("exclusive output creation");
        }

        try {
            std::size_t offset = 0;
            while (offset < size) {
                const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(
                    size - offset,
                    static_cast<std::size_t>(std::numeric_limits<DWORD>::max())));
                DWORD written = 0;
                if (!WriteFile(handle_, data + offset, chunk, &written, nullptr) ||
                    written == 0) {
                    failWin32("output write");
                }
                offset += written;
            }

            if (!CloseHandle(handle_)) {
                handle_ = INVALID_HANDLE_VALUE;
                failWin32("output close");
            }
            handle_ = INVALID_HANDLE_VALUE;
        } catch (...) {
            if (handle_ != INVALID_HANDLE_VALUE) {
                CloseHandle(handle_);
                handle_ = INVALID_HANDLE_VALUE;
            }
            DeleteFileW(path);
            throw;
        }
    }

    NewFile(const NewFile&) = delete;
    NewFile& operator=(const NewFile&) = delete;

    ~NewFile() {
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
        }
    }

private:
    HANDLE handle_ = INVALID_HANDLE_VALUE;
};

ComPtr<ID3D11Buffer> createImmutableBuffer(ID3D11Device* device,
                                           UINT byteWidth,
                                           UINT bindFlags,
                                           const void* data,
                                           const char* label) {
    D3D11_BUFFER_DESC description{};
    description.ByteWidth = byteWidth;
    description.Usage = D3D11_USAGE_IMMUTABLE;
    description.BindFlags = bindFlags;

    D3D11_SUBRESOURCE_DATA initial{};
    initial.pSysMem = data;

    ComPtr<ID3D11Buffer> buffer;
    check(device->CreateBuffer(&description, &initial, &buffer), label);
    return buffer;
}

void updateVp(ID3D11DeviceContext* context,
              ID3D11Buffer* constants,
              const std::array<float, 16>& vp) {
    // LevelConstants declares row_major float4x4 vp. Upload the supplied
    // 16 words exactly as the engine does, with no transpose.
    context->UpdateSubresource(constants, 0, nullptr, vp.data(), 0, 0);
}

D3D11_QUERY_DATA_SO_STATISTICS finishStatsQuery(
    ID3D11DeviceContext* context,
    ID3D11Query* query,
    std::uint64_t expected,
    const char* label) {
    D3D11_QUERY_DATA_SO_STATISTICS statistics{};
    for (;;) {
        const HRESULT hr = context->GetData(
            query, &statistics, sizeof(statistics), 0);
        if (hr == S_OK) {
            break;
        }
        if (hr != S_FALSE) {
            check(hr, label);
        }
    }

    if (statistics.NumPrimitivesWritten != expected ||
        statistics.PrimitivesStorageNeeded != expected) {
        std::ostringstream message;
        message << label << " stream-output count mismatch (written "
                << statistics.NumPrimitivesWritten << ", needed "
                << statistics.PrimitivesStorageNeeded << ", expected "
                << expected << ')';
        fail(message.str());
    }
    return statistics;
}

void verifyFinite(const std::byte* data,
                  std::uint64_t count,
                  const char* label) {
    for (std::uint64_t i = 0; i < count; ++i) {
        float value = 0.0f;
        std::memcpy(&value,
                    data + i * static_cast<std::uint64_t>(sizeof(float)),
                    sizeof(value));
        if (!std::isfinite(value)) {
            std::ostringstream message;
            message << label << " contains a non-finite float at index " << i;
            fail(message.str());
        }
    }
}

int run(int argc, wchar_t** argv) {
    if (argc != 4) {
        fail("usage: tree_stream_output.exe <original VSTree.dxbc> <input.bin> "
             "<output.bin>");
    }

    const std::vector<std::byte> shader = readFile(argv[1], "VSTree.dxbc");
    const std::vector<std::byte> input = readFile(argv[2], "input.bin");

    if (shader.empty()) {
        fail("VSTree.dxbc is empty");
    }
    if (input.size() < kHeaderBytes) {
        fail("input.bin is shorter than the 64-byte VP header");
    }

    const std::uint64_t payloadBytes = input.size() - kHeaderBytes;
    if (payloadBytes == 0 || payloadBytes % kRecordBytes != 0) {
        fail("input.bin payload must contain a nonzero whole number of "
             "96-byte records");
    }

    const std::uint64_t count64 = payloadBytes / kRecordBytes;
    if (count64 > std::numeric_limits<UINT>::max() ||
        count64 > std::numeric_limits<UINT>::max() / kRecordBytes ||
        count64 > std::numeric_limits<UINT>::max() /
                      (2u * kOutputVertexBytes)) {
        fail("input.bin record count is too large for D3D11 buffers");
    }

    const UINT count = static_cast<UINT>(count64);
    const UINT vertexBytes = static_cast<UINT>(count64 * kRecordBytes);
    const UINT halfBytes = static_cast<UINT>(count64 * kOutputVertexBytes);
    const UINT outputBytes = 2u * halfBytes;

    std::array<float, 16> suppliedVp{};
    std::memcpy(suppliedVp.data(), input.data(), kHeaderBytes);
    const std::byte* records = input.data() + kHeaderBytes;

    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    const D3D_FEATURE_LEVEL requestedLevel = D3D_FEATURE_LEVEL_11_0;
    D3D_FEATURE_LEVEL actualLevel = D3D_FEATURE_LEVEL_11_0;
    check(D3D11CreateDevice(nullptr,
                            D3D_DRIVER_TYPE_HARDWARE,
                            nullptr,
                            0,
                            &requestedLevel,
                            1,
                            D3D11_SDK_VERSION,
                            &device,
                            &actualLevel,
                            &context),
          "hardware D3D11 device creation");

    ComPtr<IDXGIDevice> dxgiDevice;
    check(device.As(&dxgiDevice), "DXGI device query");
    ComPtr<IDXGIAdapter> adapter;
    check(dxgiDevice->GetAdapter(&adapter), "DXGI adapter query");
    DXGI_ADAPTER_DESC adapterDescription{};
    check(adapter->GetDesc(&adapterDescription), "DXGI adapter description");
    std::wcout << L"device: " << adapterDescription.Description
               << L"\ncount: " << count << std::endl;

    const ComPtr<ID3D11Buffer> vertexBuffer = createImmutableBuffer(
        device.Get(), vertexBytes, D3D11_BIND_VERTEX_BUFFER, records,
        "immutable tree vertex buffer creation");

    D3D11_BUFFER_DESC constantsDescription{};
    constantsDescription.ByteWidth = static_cast<UINT>(kHeaderBytes);
    constantsDescription.Usage = D3D11_USAGE_DEFAULT;
    constantsDescription.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    ComPtr<ID3D11Buffer> constants;
    check(device->CreateBuffer(&constantsDescription, nullptr, &constants),
          "VP constant buffer creation");

    const D3D11_INPUT_ELEMENT_DESC inputElements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
         D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 12,
         D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R16G16B16A16_SINT, 0, 24,
         D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0,
         D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16,
         D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32,
         D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 4, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48,
         D3D11_INPUT_PER_VERTEX_DATA, 0},
    };
    ComPtr<ID3D11InputLayout> inputLayout;
    check(device->CreateInputLayout(
              inputElements,
              static_cast<UINT>(sizeof(inputElements) / sizeof(inputElements[0])),
              shader.data(),
              shader.size(),
              &inputLayout),
          "VSTree input layout creation");

    ComPtr<ID3D11VertexShader> vertexShader;
    check(device->CreateVertexShader(shader.data(), shader.size(), nullptr,
                                     &vertexShader),
          "VSTree vertex shader creation");

    const D3D11_SO_DECLARATION_ENTRY streamOutputDeclaration[] = {
        {0, "SV_Position", 0, 0, 4, 0},
    };
    const UINT streamOutputStride = static_cast<UINT>(kOutputVertexBytes);
    ComPtr<ID3D11GeometryShader> streamOutputShader;
    check(device->CreateGeometryShaderWithStreamOutput(
              shader.data(),
              shader.size(),
              streamOutputDeclaration,
              static_cast<UINT>(sizeof(streamOutputDeclaration) /
                                sizeof(streamOutputDeclaration[0])),
              &streamOutputStride,
              1,
              D3D11_SO_NO_RASTERIZED_STREAM,
              nullptr,
              &streamOutputShader),
          "VSTree stream-output shader creation");

    D3D11_BUFFER_DESC outputDescription{};
    outputDescription.ByteWidth = outputBytes;
    outputDescription.Usage = D3D11_USAGE_DEFAULT;
    outputDescription.BindFlags = D3D11_BIND_STREAM_OUTPUT;
    ComPtr<ID3D11Buffer> output;
    check(device->CreateBuffer(&outputDescription, nullptr, &output),
          "stream-output buffer creation");

    D3D11_BUFFER_DESC stagingDescription{};
    stagingDescription.ByteWidth = outputBytes;
    stagingDescription.Usage = D3D11_USAGE_STAGING;
    stagingDescription.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Buffer> staging;
    check(device->CreateBuffer(&stagingDescription, nullptr, &staging),
          "staging buffer creation");

    D3D11_QUERY_DESC queryDescription{};
    queryDescription.Query = D3D11_QUERY_SO_STATISTICS;
    ComPtr<ID3D11Query> statisticsQuery;
    check(device->CreateQuery(&queryDescription, &statisticsQuery),
          "stream-output statistics query creation");

    ID3D11Buffer* vertexBuffers[] = {vertexBuffer.Get(), vertexBuffer.Get()};
    const UINT strides[] = {static_cast<UINT>(kRecordBytes),
                            static_cast<UINT>(kRecordBytes)};
    const UINT offsets[] = {0, static_cast<UINT>(kTreeVertexBytes)};
    context->IASetInputLayout(inputLayout.Get());
    context->IASetVertexBuffers(0, 2, vertexBuffers, strides, offsets);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    context->VSSetShader(vertexShader.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, constants.GetAddressOf());
    context->GSSetShader(streamOutputShader.Get(), nullptr, 0);
    context->PSSetShader(nullptr, nullptr, 0);
    context->OMSetRenderTargets(0, nullptr, nullptr);

    const std::array<float, 16> identityVp = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };

    // SOSetTargets also resets the internal append offset. The first draw
    // writes at byte zero; rebinding at halfBytes resets the append position
    // for the supplied-VP draw, which follows the identity records.
    UINT streamOffset = 0;
    updateVp(context.Get(), constants.Get(), identityVp);
    context->SOSetTargets(1, output.GetAddressOf(), &streamOffset);
    context->Begin(statisticsQuery.Get());
    context->Draw(count, 0);
    context->End(statisticsQuery.Get());
    context->SOSetTargets(0, nullptr, nullptr);
    finishStatsQuery(context.Get(), statisticsQuery.Get(), count64,
                     "identity draw");

    streamOffset = halfBytes;
    updateVp(context.Get(), constants.Get(), suppliedVp);
    context->SOSetTargets(1, output.GetAddressOf(), &streamOffset);
    context->Begin(statisticsQuery.Get());
    context->Draw(count, 0);
    context->End(statisticsQuery.Get());
    context->SOSetTargets(0, nullptr, nullptr);
    finishStatsQuery(context.Get(), statisticsQuery.Get(), count64,
                     "supplied-VP draw");

    context->CopyResource(staging.Get(), output.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped),
          "staging buffer map");
    std::vector<std::byte> result(outputBytes);
    std::memcpy(result.data(), mapped.pData, result.size());
    context->Unmap(staging.Get(), 0);

    verifyFinite(result.data(),
                 static_cast<std::uint64_t>(count) * 4u,
                 "identity output");
    verifyFinite(result.data() + halfBytes,
                 static_cast<std::uint64_t>(count) * 4u,
                 "supplied-VP output");

    NewFile outputFile(argv[3], result.data(), result.size());
    return 0;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    try {
        return run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "tree_stream_output: " << error.what() << '\n';
        return 1;
    }
}