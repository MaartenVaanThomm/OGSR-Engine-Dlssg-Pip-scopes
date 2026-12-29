// Leads 484, 486 and 488: the list of R4 shaders an install can ask for, and the cache file test.
// Author: Claude Opus 5.6 (claude-opus-5-6).
#include "mini_test.h"

#include "../ogsr_engine/Include/r4_shader_prepare.h"

#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>

#pragma comment(lib, "d3dcompiler.lib")

namespace prepare = r4_shader_prepare;

namespace
{
std::uint32_t crc(const void* data, std::uint32_t size)
{
    const auto* p = static_cast<const std::uint8_t*>(data);
    std::uint32_t out = 0xFFFFFFFFu;
    while (size--)
    {
        out ^= *p++;
        for (int i = 0; i < 8; ++i)
            out = (out >> 1) ^ (0xEDB88320u & (0u - (out & 1u)));
    }
    return ~out;
}

std::vector<std::uint8_t> cacheFile(std::uint32_t source, const std::vector<std::uint8_t>& code)
{
    std::vector<std::uint8_t> out(8);
    const std::uint32_t head[2] = {source, crc(code.data(), static_cast<std::uint32_t>(code.size()))};
    std::memcpy(out.data(), head, 8);
    out.insert(out.end(), code.begin(), code.end());
    return out;
}

bool has(const std::vector<prepare::Job>& jobs, const char* name, const char* ext, int skin)
{
    return std::any_of(jobs.begin(), jobs.end(),
        [&](const prepare::Job& job) { return job.name == name && job.ext == ext && job.skin == skin; });
}
} // namespace

TEST(R4ShaderPrepare, VertexShadersGetEveryBoneVariant)
{
    std::vector<prepare::Job> jobs;
    prepare::addFile(jobs, "deffer_model_bump-hq.vs");
    CHECK(jobs.size() == 6);
    CHECK(has(jobs, "deffer_model_bump-hq", "vs", -1));
    for (int skin = 0; skin <= 4; ++skin)
        CHECK(has(jobs, ("deffer_model_bump-hq_" + std::to_string(skin)).c_str(), "vs", skin));
}

TEST(R4ShaderPrepare, OtherStagesOnceAndOtherFilesNever)
{
    std::vector<prepare::Job> jobs;
    for (const char* file : {"3dss_reticle_susat.ps", "3dss_reticle_susat.gs", "dx11\\tess.hs", "dx11\\tess.ds", "a.cs"})
        prepare::addFile(jobs, file);
    CHECK(jobs.size() == 5);
    CHECK(has(jobs, "dx11\\tess", "hs", -1));
    for (const char* file : {"3dss.s", "common.h", "readme", "x.", "a.vsx"})
        prepare::addFile(jobs, file);
    CHECK(jobs.size() == 5);
}

TEST(R4ShaderPrepare, TessellationNamesAreThoseOfUberDeffer)
{
    std::vector<prepare::Job> jobs;
    prepare::addTessellation(jobs);
    CHECK(jobs.size() == 12 * 17);
    CHECK(has(jobs, "deffer_model_bump(TESS_PN,)_3", "vs", 3));
    CHECK(has(jobs, "deffer_model_hud_bump(TESS_PN,USE_TDETAIL,USE_TDETAIL_BUMP,)_0", "vs", 0));
    CHECK(has(jobs, "deffer_base_hud_bump(TESS_HM,)", "ps", -1));
    CHECK(has(jobs, "dx11\\tess(TESS_PN,TESS_HM,USE_TDETAIL_BUMP,)", "ds", -1));
    std::set<std::string> names;
    for (const prepare::Job& job : jobs)
    {
        names.insert(job.name + "." + job.ext);
        CHECK(!job.options.empty());
    }
    CHECK(names.size() == jobs.size());
}

TEST(R4ShaderPrepare, CutOrChangedCacheFileIsRejected)
{
    const std::vector<std::uint8_t> code{'D', 'X', 'B', 'C', 1, 2, 3, 4, 5};
    const std::vector<std::uint8_t> file = cacheFile(77, code);
    const auto good = prepare::bytecode(file, 77, crc);
    CHECK(good.size() == code.size());
    CHECK(std::equal(good.begin(), good.end(), code.begin(), code.end()));

    CHECK(prepare::bytecode(file, 78, crc).empty()); // another source
    for (std::size_t size = 0; size < file.size(); ++size)
        CHECK(prepare::bytecode(std::span(file).first(size), 77, crc).empty());
    for (std::size_t i = 0; i < file.size(); ++i)
    {
        std::vector<std::uint8_t> changed = file;
        changed[i] ^= 1;
        CHECK(prepare::bytecode(changed, 77, crc).empty());
    }
}

// Lead 491 B: a write that fails must leave the old file, no temporary file and no stopped game.
namespace
{
struct Folder
{
    std::filesystem::path path = std::filesystem::temp_directory_path() / "r4_shader_prepare_test";
    Folder() { std::filesystem::remove_all(path); }
    ~Folder() { std::filesystem::remove_all(path); }
    std::string file(const char* name) const { return (path / name / "main-ps_5_0-8").string(); }
    std::size_t files() const
    {
        std::size_t out = 0;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(path))
            out += entry.is_regular_file();
        return out;
    }
};

std::vector<std::uint8_t> read(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

std::size_t shortWrite(const void* data, std::size_t size, std::FILE* file)
{
    std::fwrite(data, 1, size / 2, file);
    errno = ENOSPC;
    return size / 2;
}

std::size_t brokenWrite(const void*, std::size_t, std::FILE*)
{
    errno = EIO;
    return 0;
}
} // namespace

TEST(R4ShaderPrepare, CacheFileIsWrittenAndReplaced)
{
    const Folder folder;
    prepare::CacheWriter writer;
    const std::string path = folder.file("a.ps");
    CHECK(writer.write(path, std::vector<std::uint8_t>{1, 2, 3}));
    CHECK(writer.write(path, std::vector<std::uint8_t>{4, 5}));
    CHECK(read(path) == (std::vector<std::uint8_t>{4, 5}));
    CHECK(folder.files() == 1u);
    CHECK(writer.written == 2u && writer.failed == 0u && !writer.full);
}

TEST(R4ShaderPrepare, AFullDiskKeepsTheOldFileAndEndsTheBatch)
{
    const Folder folder;
    const std::string path = folder.file("a.ps");
    const std::vector<std::uint8_t> old{1, 2, 3};
    CHECK(prepare::CacheWriter{}.write(path, old));
    prepare::CacheWriter writer(shortWrite);
    CHECK(!writer.write(path, std::vector<std::uint8_t>(100, 7)));
    CHECK(!writer.write(folder.file("b.ps"), std::vector<std::uint8_t>(100, 7)));
    CHECK(!writer.write(folder.file("c.ps"), std::vector<std::uint8_t>(100, 7)));
    CHECK(read(path) == old);
    CHECK(folder.files() == 1u); // no temporary file, nothing tried after the first
    CHECK(writer.full && writer.failed == 1u && writer.untried == 2u && writer.written == 0u);
    CHECK(writer.firstPath == path && !writer.firstError.empty());
}

TEST(R4ShaderPrepare, AnotherWriteErrorGoesOnWithTheNextFile)
{
    const Folder folder;
    prepare::CacheWriter writer(brokenWrite);
    CHECK(!writer.write(folder.file("a.ps"), std::vector<std::uint8_t>{1}));
    CHECK(!writer.write(folder.file("b.ps"), std::vector<std::uint8_t>{1}));
    CHECK(folder.files() == 0u);
    CHECK(!writer.full && writer.failed == 2u && writer.untried == 0u);
    // A folder in the file's place: the rename fails, the temporary file goes.
    prepare::CacheWriter real;
    const std::string path = folder.file("c.ps");
    std::filesystem::create_directories(std::filesystem::path(path) / "inside");
    CHECK(!real.write(path, std::vector<std::uint8_t>{1}));
    CHECK(folder.files() == 0u && real.failed == 1u);
}

// Lead 499 A: only calls that reached the compiler are attempts.
namespace
{
struct MissingInclude final : ID3DInclude
{
    HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR, LPCVOID, LPCVOID*, UINT*) override { return E_FAIL; }
    HRESULT __stdcall Close(LPCVOID) override { return S_OK; }
};

struct OneShader
{
    std::string source;
    unsigned calls = 0; // of the compiler
    prepare::Result result = prepare::Result::Compiled;

    explicit OneShader(const char* text, prepare::Result cache = prepare::Result::NotCompiled) : source(text)
    {
        MissingInclude include;
        prepare::resolve(
            result,
            [&] {
                Microsoft::WRL::ComPtr<ID3DBlob> text, errors;
                return SUCCEEDED(D3DPreprocess(source.data(), source.size(), "", nullptr, &include, &text, &errors));
            },
            [&] { return cache; },
            [&] {
                ++calls;
                Microsoft::WRL::ComPtr<ID3DBlob> code, errors;
                return SUCCEEDED(D3DCompile(source.data(), source.size(), "", nullptr, &include, "main", "ps_5_0", 0, 0, &code, &errors));
            });
    }
};
} // namespace

TEST(R4ShaderPrepare, AMissingIncludeIsNoAttempt)
{
    const OneShader missing("#include \"missing.h\"\nfloat4 main() : SV_Target { return 1; }");
    CHECK(missing.result == prepare::Result::NotCompiled && missing.calls == 0u);
    const OneShader refused("float4 main() : SV_Target { return x; }");
    CHECK(refused.result == prepare::Result::Refused && refused.calls == 1u);
    const OneShader good("float4 main() : SV_Target { return 1; }");
    CHECK(good.result == prepare::Result::Compiled && good.calls == 1u);
    const OneShader cached("float4 main() : SV_Target { return 1; }", prepare::Result::Cached);
    CHECK(cached.result == prepare::Result::Cached && cached.calls == 0u);
    const OneShader kept("float4 main() : SV_Target { return 1; }", prepare::Result::Kept);
    CHECK(kept.result == prepare::Result::Kept && kept.calls == 0u);

    prepare::Counts count;
    for (const OneShader* one : {&missing, &refused, &good, &cached, &kept})
        count.add(one->result);
    CHECK(count.attempted() == 2u && count.compiled == 1u && count.refused == 1u && count.notCompiled == 1u);
    CHECK(count.cached == 1u && count.kept == 1u);
}

TEST(R4ShaderPrepare, AnExceptionStaysOnItsSideOfTheCompilerCall)
{
    const auto fail = []() -> bool { throw std::bad_alloc(); };
    const auto yes = [] { return true; };
    const auto none = [] { return prepare::Result::NotCompiled; };
    const auto run = [](auto&&... step) {
        prepare::Result result = prepare::Result::Compiled;
        try
        {
            prepare::resolve(result, step...);
        }
        catch (const std::exception&)
        {
        }
        return result;
    };
    CHECK(run(fail, none, yes) == prepare::Result::NotCompiled);
    CHECK(run(yes, []() -> prepare::Result { throw std::bad_alloc(); }, yes) == prepare::Result::NotCompiled);
    CHECK(run(yes, none, fail) == prepare::Result::Refused);
}
