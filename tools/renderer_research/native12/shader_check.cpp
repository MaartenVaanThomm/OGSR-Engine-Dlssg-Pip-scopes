// shader_check.cpp — standalone CPU-only checker for R4 shaders_cache blobs.
//
// Reads every per-permutation entry below an R4 `shaders_cache` directory
// (see ogsr_engine/Layers/xrRenderPC_R4/r4.cpp: each file holds a CRC32 of
// the preprocessed source, a CRC32 of the compiled bytecode, then raw
// DXBC), requires the stored bytecode CRC32, requires filename/stage
// consistency, reflects the bindings with r5_native_shader.h and emits one
// machine-readable record per entry (JSON or TSV) with the relative path,
// the stage and every binding in reflection order for independent
// cross-checks against an independent RDEF decode.
//
// `--self-test` runs the negative suite instead of scanning: wrong stage,
// malformed input, missing/excess bindings and mutated register, name,
// size, count and dimension cases, plus an unsupported-resource case.
//
// Windows MSVC only. CPU only: no GPU, no device creation, no engine
// build. Compile from the repository root, e.g. TEMP build:
//
//   cl /std:c++20 /W4 /WX /DNOMINMAX /EHsc /I<repo> \
//     tools\renderer_research\native12\shader_check.cpp \
//     /link d3dcompiler.lib /OUT:%TEMP%\shader_check.exe
//
// Usage:
//   shader_check <shaders_cache_dir> [--format json|tsv]
//   shader_check --self-test [--format json|tsv]
//
// Exit codes: 0 all entries ok (or all self-tests passed), 1 an entry or a
// self-test failed, 2 usage or fatal I/O error. The report goes to stdout;
// progress and failures go to stderr.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d3dcompiler.h>

#include "ogsr_engine/Layers/xrRenderDX10/r5_native_shader.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
namespace r5n = r5::native;

namespace
{
// Standard CRC-32 (ISO 3309, zlib-compatible): the R4 cache stores
// crc32(preprocessed) then crc32(bytecode) ahead of the DXBC bytes.
UINT crc32Bytes(const void* data, size_t size) noexcept
{
    static UINT table[256];
    static bool ready = false;
    if (!ready)
    {
        for (UINT i = 0; i < 256; ++i)
        {
            UINT c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        ready = true;
    }
    UINT crc = 0xFFFFFFFFu;
    const auto* p = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < size; ++i)
        crc = table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

std::string stageProfile(UINT stage)
{
    switch (stage)
    {
    case 0: return "ps_5_0";
    case 1: return "vs_5_0";
    case 2: return "gs_5_0";
    case 3: return "hs_5_0";
    case 4: return "ds_5_0";
    default: return "unknown";
    }
}

bool stageFromExtension(const std::string& ext, UINT& stage)
{
    if (ext == "ps") { stage = 0; return true; }
    if (ext == "vs") { stage = 1; return true; }
    if (ext == "gs") { stage = 2; return true; }
    if (ext == "hs") { stage = 3; return true; }
    if (ext == "ds") { stage = 4; return true; }
    return false;
}

std::string escapeJson(const std::string& s)
{
    std::string out;
    for (char c : s)
    {
        switch (c)
        {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20)
            {
                char buf[8]{};
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                out += buf;
            }
            else
            {
                out += c;
            }
        }
    }
    return out;
}

// Splits "<entry>-<target>-<flags>"; entry itself may contain dashes, so
// the split anchors on the last two dashes.
bool parseEntryName(const std::string& file, std::string& entry, std::string& target, UINT& flags)
{
    const size_t last = file.rfind('-');
    if (last == std::string::npos || last + 1 >= file.size())
        return false;
    const size_t prev = file.rfind('-', last - 1);
    if (prev == std::string::npos || prev + 1 >= last)
        return false;
    entry = file.substr(0, prev);
    target = file.substr(prev + 1, last - prev - 1);
    const std::string hex = file.substr(last + 1);
    if (hex.empty() || hex.size() > 8)
        return false;
    UINT value = 0;
    for (char c : hex)
    {
        value <<= 4;
        if (c >= '0' && c <= '9') { value |= static_cast<UINT>(c - '0'); }
        else if (c >= 'a' && c <= 'f') { value |= static_cast<UINT>(c - 'a' + 10); }
        else if (c >= 'A' && c <= 'F') { value |= static_cast<UINT>(c - 'A' + 10); }
        else { return false; }
    }
    flags = value;
    return true;
}

struct EntryResult
{
    std::string path; // shaders_cache-relative, forward slashes
    std::string entry;
    std::string target;
    UINT flags = 0;
    UINT stage = 0;
    UINT crc = 0;
    bool ok = false;
    std::string error;
    r5n::ShaderInfo info;
};

EntryResult checkEntry(const std::string& relPath, const fs::path& file)
{
    EntryResult result;
    result.path = relPath;

    // The file's parent directory must be <name>.<stage-ext>; grouping
    // directories may sit above it (e.g. shaders_cache/dx11/<name>.ds).
    // Anything else is recorded as an error, never silently skipped.
    const std::string dirName = file.parent_path().filename().generic_string();
    if (dirName.empty() || dirName == relPath)
    {
        result.error = "file outside a <name>.<ext> directory";
        return result;
    }
    const size_t dot = dirName.rfind('.');
    if (dot == std::string::npos)
    {
        result.error = "parent directory has no stage extension";
        return result;
    }
    UINT extStage = 0;
    if (!stageFromExtension(dirName.substr(dot + 1), extStage))
    {
        result.error = "unknown stage extension";
        return result;
    }
    if (!parseEntryName(file.filename().generic_string(), result.entry, result.target, result.flags))
    {
        result.error = "entry name is not <entry>-<target>-<flags>";
        return result;
    }
    if (result.target != stageProfile(extStage))
    {
        result.error = "target " + result.target + " disagrees with ." + dirName.substr(dot + 1);
        return result;
    }

    std::ifstream in(file, std::ios::binary);
    if (!in)
    {
        result.error = "cannot open file";
        return result;
    }
    in.seekg(0, std::ios::end);
    const long long total = in.tellg();
    if (total < 12)
    {
        result.error = "file smaller than CRC header plus DXBC magic";
        return result;
    }
    in.seekg(0, std::ios::beg);
    std::vector<unsigned char> raw(static_cast<size_t>(total));
    in.read(reinterpret_cast<char*>(raw.data()), total);
    if (!in)
    {
        result.error = "short read";
        return result;
    }
    UINT stored = 0;
    std::memcpy(&stored, raw.data() + 4, sizeof(stored));
    const size_t bodySize = raw.size() - 8;
    const unsigned char* body = raw.data() + 8;
    result.crc = crc32Bytes(body, bodySize);
    if (result.crc != stored)
    {
        result.error = "bytecode CRC32 mismatch";
        return result;
    }
    if (bodySize < 4 || std::memcmp(body, "DXBC", 4) != 0)
    {
        result.error = "not a DXBC blob";
        return result;
    }

    r5n::ShaderInfo info;
    const HRESULT hr = r5n::reflectShader(body, bodySize, extStage, info);
    if (FAILED(hr))
    {
        char buf[64]{};
        std::snprintf(buf, sizeof(buf), "reflectShader failed: 0x%08X", static_cast<unsigned>(hr));
        result.error = buf;
        return result;
    }
    if (info.stage != extStage)
    {
        result.error = "reflected stage disagrees with filename";
        return result;
    }
    result.stage = info.stage;
    result.info = std::move(info);
    result.ok = true;
    return result;
}

void emitJson(const std::vector<EntryResult>& entries, std::ostream& out)
{
    size_t okCount = 0;
    out << "{\"entries\":[";
    for (size_t i = 0; i < entries.size(); ++i)
    {
        const EntryResult& e = entries[i];
        okCount += e.ok ? 1 : 0;
        if (i > 0) { out << ","; }
        out << "{\"path\":\"" << escapeJson(e.path) << "\",\"ok\":" << (e.ok ? "true" : "false");
        if (!e.ok)
        {
            out << ",\"error\":\"" << escapeJson(e.error) << "\"}";
            continue;
        }
        out << ",\"entry\":\"" << escapeJson(e.entry) << "\",\"target\":\"" << escapeJson(e.target) << "\"";
        out << ",\"flags\":" << e.flags << ",\"stage\":" << e.stage;
        out << ",\"profile\":\"" << stageProfile(e.stage) << "\"";
        char crcBuf[16]{};
        std::snprintf(crcBuf, sizeof(crcBuf), "%08x", e.crc);
        out << ",\"crc32\":\"" << crcBuf << "\",\"bindings\":[";
        for (size_t b = 0; b < e.info.bindings.size(); ++b)
        {
            const r5n::ShaderBinding& bind = e.info.bindings[b];
            if (b > 0) { out << ","; }
            out << "{\"name\":\"" << escapeJson(bind.name) << "\",\"type\":" << bind.type
                << ",\"slot\":" << bind.slot << ",\"count\":" << bind.count
                << ",\"dimension\":" << bind.dimension << ",\"bytes\":" << bind.bytes << "}";
        }
        out << "]}";
    }
    out << "],\"summary\":{\"total\":" << entries.size() << ",\"ok\":" << okCount
        << ",\"failed\":" << (entries.size() - okCount) << "}}\n";
}

void emitTsv(const std::vector<EntryResult>& entries, std::ostream& out)
{
    out << "path\tstage\tindex\tname\ttype\tslot\tcount\tdimension\tbytes\tok\terror\n";
    for (const EntryResult& e : entries)
    {
        if (!e.ok)
        {
            out << e.path << "\t\t\t\t\t\t\t\t\t0\t" << e.error << "\n";
            continue;
        }
        if (e.info.bindings.empty())
        {
            out << e.path << "\t" << e.stage << "\t\t\t\t\t\t\t\t1\t\n";
            continue;
        }
        for (size_t b = 0; b < e.info.bindings.size(); ++b)
        {
            const r5n::ShaderBinding& bind = e.info.bindings[b];
            out << e.path << "\t" << e.stage << "\t" << b << "\t" << bind.name << "\t" << bind.type
                << "\t" << bind.slot << "\t" << bind.count << "\t" << bind.dimension << "\t"
                << bind.bytes << "\t1\t\n";
        }
    }
}

const char kVsSrc[] = "cbuffer CB0 : register(b0) { float4x4 m; };\n"
                      "Texture2D s_base : register(t0);\n"
                      "SamplerState smp_base : register(s0);\n"
                      "struct Vin { float4 p : POSITION; float2 t : TEXCOORD0; };\n"
                      "float4 main(Vin v) : SV_POSITION { return mul(m, v.p) + s_base.SampleLevel(smp_base, v.t, 0).x; }\n";

const char kPsSrc[] = "cbuffer CB0 : register(b0) { float4x4 m; };\n"
                      "Texture2D s_base : register(t0);\n"
                      "SamplerState smp_base : register(s0);\n"
                      "float4 main(float4 p : SV_POSITION, float2 t : TEXCOORD0) : SV_TARGET\n"
                      "{ return mul(m, p) + s_base.Sample(smp_base, t).x; }\n";

const char kGsSrc[] = "cbuffer CBG : register(b1) { float4 g; };\n"
                      "struct Gin { float4 p : SV_POSITION; };\n"
                      "struct Gout { float4 p : SV_POSITION; };\n"
                      "[maxvertexcount(3)]\n"
                      "void main(point Gin input[1], inout TriangleStream<Gout> stream)\n"
                      "{ Gout o; o.p = input[0].p + g; stream.Append(o); stream.RestartStrip(); }\n";

const char kStructuredSrc[] = "StructuredBuffer<float4> buf : register(t3);\n"
                              "float4 main(float4 p : SV_POSITION) : SV_TARGET { return buf[0]; }\n";

const char kTrivialVsSrc[] = "float4 main(float4 p : POSITION) : SV_POSITION { return p; }\n";

const char kCsSrc[] = "RWStructuredBuffer<float> outBuf : register(u0);\n"
                      "[numthreads(1, 1, 1)]\n"
                      "void main(uint3 id : SV_DispatchThreadID) { outBuf[id.x] = 1.0; }\n";

struct Blob
{
    Microsoft::WRL::ComPtr<ID3DBlob> keep;
    const void* data = nullptr;
    size_t size = 0;
    bool valid = false;
};

Blob compile(const char* src, const char* target)
{
    Blob blob;
    Microsoft::WRL::ComPtr<ID3DBlob> code;
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    const HRESULT hr = D3DCompile(src, std::strlen(src), nullptr, nullptr, nullptr, "main", target,
                                  D3DCOMPILE_OPTIMIZATION_LEVEL0, 0, &code, &errors);
    if (FAILED(hr) || !code)
    {
        if (errors)
            std::cerr << "D3DCompile " << target << " failed: "
                      << static_cast<const char*>(errors->GetBufferPointer()) << "\n";
        return blob;
    }
    blob.keep = code;
    blob.data = code->GetBufferPointer();
    blob.size = code->GetBufferSize();
    blob.valid = true;
    return blob;
}

const r5n::ShaderBinding* findBinding(const r5n::ShaderInfo& info, const char* name)
{
    for (const r5n::ShaderBinding& b : info.bindings)
    {
        if (b.name == name)
            return &b;
    }
    return nullptr;
}

int runSelfTest()
{
    int passed = 0;
    int failed = 0;
    auto check = [&](bool cond, const char* name) {
        if (cond) { ++passed; std::cout << "PASS " << name << "\n"; }
        else { ++failed; std::cerr << "FAIL " << name << "\n"; }
    };

    const Blob vs = compile(kVsSrc, "vs_5_0");
    const Blob ps = compile(kPsSrc, "ps_5_0");
    const Blob gs = compile(kGsSrc, "gs_5_0");
    const Blob structured = compile(kStructuredSrc, "ps_5_0");
    const Blob trivial = compile(kTrivialVsSrc, "vs_5_0");
    const Blob cs = compile(kCsSrc, "cs_5_0");
    const Blob oldVs = compile(kTrivialVsSrc, "vs_4_0");
    check(vs.valid && ps.valid && gs.valid && structured.valid && trivial.valid && cs.valid &&
              oldVs.valid,
          "self-test fixtures compile");
    if (!vs.valid || !ps.valid)
        return 1;

    r5n::ShaderInfo vsInfo;
    check(SUCCEEDED(r5n::reflectShader(vs.data, vs.size, 1, vsInfo)) && vsInfo.stage == 1 &&
              vsInfo.bindings.size() == 3,
          "reflect vs ok");
    const r5n::ShaderBinding* cb = findBinding(vsInfo, "CB0");
    const r5n::ShaderBinding* tex = findBinding(vsInfo, "s_base");
    const r5n::ShaderBinding* smp = findBinding(vsInfo, "smp_base");
    check(cb && cb->type == 0 && cb->slot == 0 && cb->count == 1 && cb->dimension == 0 &&
              cb->bytes == 64,
          "reflect vs cbuffer fields");
    check(tex && tex->type == 2 && tex->slot == 0 && tex->count == 1 && tex->dimension == 4 &&
              tex->bytes == 0,
          "reflect vs texture fields");
    check(smp && smp->type == 3 && smp->slot == 0 && smp->count == 1 && smp->dimension == 0 &&
              smp->bytes == 0,
          "reflect vs sampler fields");

    r5n::ShaderInfo gsInfo;
    check(SUCCEEDED(r5n::reflectShader(gs.data, gs.size, 2, gsInfo)) && gsInfo.stage == 2,
          "reflect gs ok");

    r5n::ShaderInfo emptyInfo;
    check(SUCCEEDED(r5n::reflectShader(trivial.data, trivial.size, 1, emptyInfo)) &&
              emptyInfo.bindings.empty(),
          "reflect resourceless vs ok");

    r5n::ShaderInfo junk;
    check(r5n::reflectShader(vs.data, vs.size, 0, junk) == E_INVALIDARG, "wrong stage vs-as-ps");
    check(r5n::reflectShader(ps.data, ps.size, 1, junk) == E_INVALIDARG, "wrong stage ps-as-vs");
    check(r5n::reflectShader(vs.data, vs.size, 5, junk) == E_INVALIDARG, "bad expected stage 5");
    check(r5n::reflectShader(vs.data, vs.size, 99, junk) == E_INVALIDARG, "bad expected stage 99");

    r5n::ShaderInfo csInfo;
    check(r5n::reflectShader(cs.data, cs.size, 0, csInfo) == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED),
          "compute stage rejected");
    r5n::ShaderInfo structInfo;
    check(r5n::reflectShader(structured.data, structured.size, 0, structInfo) ==
              HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED),
          "structured srv dimension rejected");

    r5n::ShaderInfo oldInfo;
    check(r5n::reflectShader(oldVs.data, oldVs.size, 1, oldInfo) ==
              HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED),
          "non-5.0 shader model rejected");

    const char garbage[] = "this is not shader bytecode at all, only words";
    check(FAILED(r5n::reflectShader(garbage, sizeof(garbage), 0, junk)), "garbage rejected");
    check(FAILED(r5n::reflectShader(vs.data, vs.size < 64 ? vs.size : 64, 1, junk)),
          "truncated dxbc rejected");
    check(r5n::reflectShader(nullptr, 64, 1, junk) == E_INVALIDARG, "null code rejected");
    check(r5n::reflectShader(vs.data, 0, 1, junk) == E_INVALIDARG, "zero size rejected");

    check(SUCCEEDED(r5n::validateBindings(vsInfo, vsInfo.bindings)), "validate exact ok");
    check(SUCCEEDED(r5n::validateBindings(emptyInfo, {})), "validate empty ok");
    if (vsInfo.bindings.size() != 3)
        return 1; // field checks above already failed; do not cascade

    std::vector<r5n::ShaderBinding> missing = vsInfo.bindings;
    missing.pop_back();
    check(FAILED(r5n::validateBindings(vsInfo, missing)), "validate missing rejected");

    std::vector<r5n::ShaderBinding> excess = vsInfo.bindings;
    excess.push_back(excess.front());
    excess.back().name = "nope_not_here";
    check(FAILED(r5n::validateBindings(vsInfo, excess)), "validate excess rejected");

    auto mutated = [&](size_t index, const char* field, auto set) {
        std::vector<r5n::ShaderBinding> copy = vsInfo.bindings;
        set(copy[index]);
        char name[96]{};
        std::snprintf(name, sizeof(name), "validate mutated %s rejected", field);
        check(FAILED(r5n::validateBindings(vsInfo, copy)), name);
    };
    mutated(0, "name", [](r5n::ShaderBinding& b) { b.name += "_x"; });
    mutated(0, "type", [](r5n::ShaderBinding& b) { b.type ^= 1; });
    mutated(0, "register", [](r5n::ShaderBinding& b) { b.slot += 100; });
    mutated(0, "count", [](r5n::ShaderBinding& b) { b.count += 1; });
    mutated(1, "dimension", [](r5n::ShaderBinding& b) { b.dimension = 8; });
    mutated(0, "size", [](r5n::ShaderBinding& b) { b.bytes += 16; });

    std::vector<r5n::ShaderBinding> dup = vsInfo.bindings;
    dup.back() = dup.front();
    check(FAILED(r5n::validateBindings(vsInfo, dup)), "validate duplicate rejected");

    r5n::ShaderInfo dirty;
    dirty.stage = 99;
    r5n::ShaderBinding filler;
    filler.name = "stale";
    filler.type = 0;
    filler.slot = 7;
    filler.count = 1;
    dirty.bindings.push_back(filler);
    check(FAILED(r5n::reflectShader(garbage, sizeof(garbage), 0, dirty)) && dirty.stage == 0 &&
              dirty.bindings.empty(),
          "failure clears out");

    std::cout << "self-test: " << passed << " passed, " << failed << " failed\n";
    return failed == 0 ? 0 : 1;
}

int runScan(const fs::path& root, const std::string& format)
{
    std::error_code ec;
    if (!fs::is_directory(root, ec))
    {
        std::cerr << "not a directory: " << root.generic_string() << "\n";
        return 2;
    }
    std::vector<std::string> relFiles;
    for (const auto& entry : fs::recursive_directory_iterator(root, ec))
    {
        if (ec)
        {
            std::cerr << "cannot enumerate " << root.generic_string() << ": " << ec.message() << "\n";
            return 2;
        }
        if (entry.is_regular_file(ec) && !ec)
            relFiles.push_back(fs::relative(entry.path(), root, ec).generic_string());
    }
    if (ec)
    {
        std::cerr << "cannot enumerate " << root.generic_string() << ": " << ec.message() << "\n";
        return 2;
    }
    std::sort(relFiles.begin(), relFiles.end());

    // Directories with no cache files anywhere below them are failures,
    // not silent omissions.
    std::vector<std::string> relDirs;
    for (const auto& entry : fs::recursive_directory_iterator(root, ec))
    {
        if (ec)
        {
            std::cerr << "cannot enumerate " << root.generic_string() << ": " << ec.message() << "\n";
            return 2;
        }
        if (entry.is_directory(ec) && !ec)
            relDirs.push_back(fs::relative(entry.path(), root, ec).generic_string());
    }
    if (ec)
    {
        std::cerr << "cannot enumerate " << root.generic_string() << ": " << ec.message() << "\n";
        return 2;
    }
    std::sort(relDirs.begin(), relDirs.end());

    std::vector<EntryResult> results;
    for (const std::string& rel : relFiles)
        results.push_back(checkEntry(rel, root / fs::path(rel)));
    for (const std::string& dir : relDirs)
    {
        const std::string prefix = dir + "/";
        const bool hasFiles = std::any_of(relFiles.begin(), relFiles.end(),
                                           [&](const std::string& f) {
                                               return f.compare(0, prefix.size(), prefix) == 0;
                                           });
        if (!hasFiles)
        {
            EntryResult empty;
            empty.path = dir;
            empty.error = "empty directory";
            results.push_back(empty);
        }
    }

    size_t failedCount = 0;
    for (const EntryResult& e : results)
    {
        if (!e.ok)
        {
            ++failedCount;
            std::cerr << "FAIL " << e.path << ": " << e.error << "\n";
        }
    }
    if (format == "tsv")
        emitTsv(results, std::cout);
    else
        emitJson(results, std::cout);
    std::cerr << results.size() << " entries, " << failedCount << " failed\n";
    return failedCount == 0 ? 0 : 1;
}

int run(int argc, char** argv)
{
    bool selfTest = false;
    std::string format = "json";
    std::string dir;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--self-test")
            selfTest = true;
        else if (arg == "--format" && i + 1 < argc)
            format = argv[++i];
        else if (arg.rfind("--", 0) == 0)
        {
            std::cerr << "unknown option: " << arg << "\n";
            return 2;
        }
        else if (dir.empty())
            dir = arg;
        else
        {
            std::cerr << "unexpected argument: " << arg << "\n";
            return 2;
        }
    }
    if (format != "json" && format != "tsv")
    {
        std::cerr << "format must be json or tsv\n";
        return 2;
    }
    if (selfTest)
        return runSelfTest();
    if (dir.empty())
    {
        std::cerr << "usage: shader_check <shaders_cache_dir> [--format json|tsv]\n"
                     "       shader_check --self-test\n";
        return 2;
    }
    return runScan(dir, format);
}
} // namespace

int main(int argc, char** argv)
{
    try
    {
        return run(argc, argv);
    }
    catch (const std::exception& e)
    {
        std::cerr << "fatal: " << e.what() << "\n";
        return 2;
    }
    catch (...)
    {
        std::cerr << "fatal: unknown exception\n";
        return 2;
    }
}
