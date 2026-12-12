#pragma once
#include "proof.h"
#include <wincrypt.h>
#include <string>
#include <mutex>
#include <unordered_map>
#include <fstream>
#include <stdexcept>
#pragma comment(lib, "crypt32.lib")

namespace vkproof
{
namespace
{
std::string hash(const void* p, size_t n)
{
    BYTE digest[32];
    DWORD size = sizeof(digest);
    if (!p || n > MAXDWORD || !CryptHashCertificate2(L"SHA256", 0, nullptr, static_cast<const BYTE*>(p),
            static_cast<DWORD>(n), digest, &size) || size != sizeof(digest))
        return "invalid";
    std::string result;
    for (auto byte : digest)
    {
        constexpr char hex[] = "0123456789abcdef";
        result += hex[byte >> 4];
        result += hex[byte & 15];
    }
    return result;
}

struct Record
{
    const void* hardware{};
    std::string text, dxbc;
};
struct Build
{
    std::string text;
    std::unordered_map<const void*, unsigned> parents;
    unsigned next = 0;
    const void* root{};
    bool compile = false;
};
thread_local std::string sourcePath;
thread_local Build current;
std::mutex guard;
std::unordered_map<const void*, Record> records;
}

void source(const char* path) { sourcePath = path; }

void begin(const char* name, const char* entry, const char* profile, unsigned flags, const void* bytes, size_t size)
{
    current = {};
    current.root = bytes;
    current.parents[bytes] = 0;
    current.text = std::string("stage\t") + name + "\t" + entry + "\t" + profile + "\t" +
        std::to_string(flags) + "\nsource\t" + sourcePath + "\t" + hash(bytes, size) + "\n";
    sourcePath.clear();
}
void define(const char* name, const char* value)
{
    current.text += std::string("macro\t") + name + "\t" + (value ? value : "<null>") + "\n";
}
void includeFile(const char* requested, const char* resolved, const void* parent, const void* data, size_t size)
{
    const auto it = current.parents.find(parent);
    const auto index = !parent ? "0" : it == current.parents.end() ? "unknown" : std::to_string(it->second);
    current.text += std::string(current.compile ? "compile\t" : "include\t") + index + "\t" + requested + "\t" +
        resolved + "\t" + hash(data, size) + "\n";
    current.parents[data] = ++current.next;
}
void preprocessed(const void* data, size_t size)
{
    current.text += "preprocessed\t" + hash(data, size) + "\n";
    current.compile = true;
    current.next = 0;
    current.parents.clear();
    current.parents[current.root] = 0;
}
void compiled(const void* wrapper, const void* hardware, const void* bytes, size_t size, bool hit)
{
    Record item{hardware, current.text + (hit ? "hit\t" : "miss\t"), hash(bytes, size)};
    std::lock_guard lock(guard);
    records[wrapper] = std::move(item);
}
void forget(const void* wrapper)
{
    std::lock_guard lock(guard);
    records.erase(wrapper);
}

static std::string stage(char kind, const void* actual, const frozen::Bytes& code)
{
    const auto selection = bound(kind);
    std::lock_guard lock(guard);
    const auto it = records.find(selection.wrapper);
    if (!actual || selection.hardware != actual || it == records.end() || it->second.hardware != actual ||
        it->second.dxbc != hash(code.data(), code.size()))
        throw std::runtime_error("unverified shader selection");
    return it->second.text + it->second.dxbc + "\n";
}

static std::string compilerHash()
{
    wchar_t file[MAX_PATH]{};
    auto module = GetModuleHandleW(L"d3dcompiler_47.dll");
    if (!module || GetModuleFileNameW(module, file, MAX_PATH) >= MAX_PATH || !*file)
        throw std::runtime_error("compiler unavailable");
    std::ifstream input(file, std::ios::binary);
    std::vector<char> image((std::istreambuf_iterator<char>(input)), {});
    if (image.empty() || input.bad()) throw std::runtime_error("compiler read failed");
    return hash(image.data(), image.size());
}

// Deferred-context stage proof: the selection recorded on `contextId` must name a wrapper whose
// compile record produced exactly `actual`. With `code` the DXBC hash is also checked against it.
static std::string stage(unsigned contextId, char kind, const void* actual, const frozen::Bytes* code)
{
    const auto selection = bound(contextId, kind);
    std::lock_guard lock(guard);
    const auto it = records.find(selection.wrapper);
    if (!actual || !selection.wrapper || selection.hardware != actual || it == records.end() ||
        it->second.hardware != actual || (code && it->second.dxbc != hash(code->data(), code->size())))
        throw std::runtime_error("unverified shader selection");
    return it->second.text + it->second.dxbc + "\n";
}

// Proof for a draw recorded on deferred context `contextId` with the original bound hardware shaders
// (as returned by VSGetShader/PSGetShader/GSGetShader on that context; gs may be null). `draw` is
// optional; when given, its DXBC and geometry-stage presence are cross-checked. Throws
// std::runtime_error("unverified shader selection") when the selection is missing or stale.
static std::string snapshot(unsigned contextId, ID3D11VertexShader* vs, ID3D11PixelShader* ps,
    ID3D11GeometryShader* gs, const frozen::Draw* draw = nullptr)
{
    if (draw && bool(gs) != !draw->gs.code.empty()) throw std::runtime_error("geometry binding mismatch");
    return "vkproof1\t" + compilerHash() + "\n" +
        stage(contextId, 'v', vs, draw ? &draw->vs.code : nullptr) +
        (gs ? stage(contextId, 'g', gs, draw ? &draw->gs.code : nullptr) : std::string{}) +
        stage(contextId, 'p', ps, draw ? &draw->ps.code : nullptr);
}

static std::string snapshot(ID3D11DeviceContext* context, const frozen::Draw& draw)
{
    ID3D11GeometryShader* gs{};
    context->GSGetShader(&gs, nullptr, nullptr);
    if (gs) gs->Release();
    if (bool(gs) != !draw.gs.code.empty()) throw std::runtime_error("geometry binding mismatch");
    ID3D11VertexShader* vs{};
    ID3D11PixelShader* ps{};
    context->VSGetShader(&vs, nullptr, nullptr);
    context->PSGetShader(&ps, nullptr, nullptr);
    // The immediate context retains the bindings.
    if (vs) vs->Release();
    if (ps) ps->Release();
    return "vkproof1\t" + compilerHash() + "\n" +
        stage('v', vs, draw.vs.code) + (gs ? stage('g', gs, draw.gs.code) : std::string{}) +
        stage('p', ps, draw.ps.code);
}

static void write(const std::wstring& path, const std::string& text)
{
    const auto sidecar = path + L".provenance";
    HANDLE file = CreateFileW(sidecar.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("cannot create provenance");
    DWORD written{};
    bool ok = text.size() <= MAXDWORD && WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr)
        && written == text.size();
    if (!CloseHandle(file) || !ok)
    {
        DeleteFileW(sidecar.c_str());
        throw std::runtime_error("cannot write provenance");
    }
}
}
