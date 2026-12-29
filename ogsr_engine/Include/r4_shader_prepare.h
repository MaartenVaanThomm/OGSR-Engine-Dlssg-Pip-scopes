#pragma once
// Leads 484, 486 and 488: which R4 shaders an install can ask for, and whether a file of the shader
// cache can be used. Standard library only; tests/test_r4_shader_prepare.cpp.
// Author: Claude Opus 5.6 (claude-opus-5-6).

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace r4_shader_prepare
{
struct Job
{
    std::string file; // below shaders\r3, no extension, lower case
    std::string ext; // vs, ps, gs, hs, ds or cs
    std::string name; // as CResourceManager names it: options in brackets, then the bone count
    int skin = -1; // -1 unskinned, 0..4 the engine's skinning option
    std::vector<const char*> options; // extra macros of uber_deffer, all set to 1
};

inline bool isStage(std::string_view ext)
{
    return ext == "vs" || ext == "ps" || ext == "gs" || ext == "hs" || ext == "ds" || ext == "cs";
}

// One shader file. A vertex shader gets _0.._4 when a skinned model asks for it (_CreateVS), whatever
// its text says, so every vertex shader is listed for all of them.
inline void addFile(std::vector<Job>& out, std::string_view path)
{
    const std::size_t dot = path.rfind('.');
    if (dot == std::string_view::npos || !isStage(path.substr(dot + 1)))
        return;
    Job job;
    job.file = path.substr(0, dot);
    job.ext = path.substr(dot + 1);
    job.name = job.file;
    out.push_back(job);
    if (job.ext != "vs")
        return;
    for (int skin = 0; skin <= 4; ++skin)
    {
        job.skin = skin;
        job.name = job.file + "_" + std::to_string(skin);
        out.push_back(job);
    }
}

// The names uber_deffer builds for a model with tessellation on. A lightmapped surface
// (USE_LM_HEMI) belongs to the level and is created while the level loads.
inline void addTessellation(std::vector<Job>& out)
{
    for (int method = 1; method <= 3; ++method)
        for (int detail = 0; detail < 4; ++detail)
        {
            Job job;
            std::string list = "(";
            const auto option = [&](bool on, const char* macro) {
                if (!on)
                    return;
                job.options.push_back(macro);
                list += macro;
                list += ",";
            };
            option((method & 1) != 0, "TESS_PN");
            option((method & 2) != 0, "TESS_HM");
            option((detail & 1) != 0, "USE_TDETAIL");
            option((detail & 2) != 0, "USE_TDETAIL_BUMP");
            list += ")";
            const auto add = [&](const char* file, const char* ext, int skin) {
                job.file = file;
                job.ext = ext;
                job.skin = skin;
                job.name = job.file + list + (skin < 0 ? "" : "_" + std::to_string(skin));
                out.push_back(job);
            };
            add("deffer_base_bump", "vs", -1);
            for (int skin = 0; skin <= 4; ++skin)
            {
                add("deffer_model_bump", "vs", skin);
                add("deffer_model_hud_bump", "vs", skin);
            }
            for (const char* file :
                {"deffer_base_bump", "deffer_base_aref_bump", "deffer_base_hud_bump", "deffer_base_hud_aref_bump"})
                add(file, "ps", -1);
            add("dx11\\tess", "hs", -1);
            add("dx11\\tess", "ds", -1);
        }
}

enum class Result
{
    NotCompiled, // it failed before the compiler was called, for example a missing include
    Refused, // the compiler was called and failed, as it would for the engine
    Cached,
    Kept, // cached for another shadow map size, which the engine sets before it asks for this one
    Compiled
};

// One shader: preprocess() returns whether its text is there, find() returns Cached or Kept for a usable
// cache file and anything else without one, compile() returns success. The result is right at every
// moment, so an exception in one of them leaves it on the correct side of the compiler call.
template <class Preprocess, class Find, class Compile>
void resolve(Result& result, Preprocess&& preprocess, Find&& find, Compile&& compile)
{
    result = Result::NotCompiled;
    if (!preprocess())
        return;
    if (const Result found = find(); found == Result::Cached || found == Result::Kept)
    {
        result = found;
        return;
    }
    result = Result::Refused;
    if (compile())
        result = Result::Compiled;
}

struct Counts
{
    unsigned cached{}, kept{}, compiled{}, refused{}, notCompiled{};

    void add(Result result)
    {
        ++(result == Result::Cached ? cached : result == Result::Kept ? kept : result == Result::Compiled ? compiled :
           result == Result::Refused ? refused : notCompiled);
    }
    unsigned attempted() const { return compiled + refused; } // calls that reached the compiler
};

// Bytecode inside a cache file written by CRender::shader_compile (checksum of the preprocessed
// source, checksum of the bytecode, bytecode), or empty when the file is cut, damaged or of another
// source. The same two tests as shader_compile.
template <class Crc32>
std::span<const std::uint8_t> bytecode(std::span<const std::uint8_t> file, std::uint32_t sourceCrc, Crc32&& crc32)
{
    std::uint32_t head[2];
    if (file.size() <= sizeof(head))
        return {};
    std::memcpy(head, file.data(), sizeof(head));
    const auto code = file.subspan(sizeof(head));
    if (head[0] != sourceCrc || head[1] != crc32(code.data(), static_cast<std::uint32_t>(code.size())))
        return {};
    return code;
}

// Writes the cache files of one batch. A file is written beside its place and renamed when it is
// complete, so a full disk or a stopped game never leaves a cut file, and the old one stays. Nothing
// here stops the game: the engine compiles a missing shader when it needs it. After the first "disk
// full" the rest of the batch isn't tried.
class CacheWriter
{
public:
    using Put = std::size_t (*)(const void* data, std::size_t size, std::FILE* file);
    explicit CacheWriter(Put put = [](const void* data, std::size_t size, std::FILE* file) {
        return std::fwrite(data, 1, size, file);
    }) : put_(put) {}

    bool write(const std::string& path, std::span<const std::uint8_t> bytes)
    {
        if (full)
        {
            ++untried;
            return false;
        }
        const std::string temporary = path + ".tmp";
        const int error = store(path, temporary, bytes);
        if (error == 0)
        {
            ++written;
            return true;
        }
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        if (failed++ == 0)
        {
            firstPath = path;
            firstError = std::generic_category().message(error);
        }
        full = error == ENOSPC;
        return false;
    }

    unsigned written = 0;
    unsigned failed = 0;
    unsigned untried = 0;
    bool full = false;
    std::string firstPath, firstError;

private:
    int store(const std::string& path, const std::string& temporary, std::span<const std::uint8_t> bytes) const
    {
        std::error_code code;
        std::filesystem::create_directories(std::filesystem::path(path).parent_path(), code);
        std::FILE* file = nullptr;
        if (const int error = fopen_s(&file, temporary.c_str(), "wb"); error != 0 || !file)
            return error != 0 ? error : EIO;
        std::setvbuf(file, nullptr, _IONBF, 0); // the write itself reports the error, not the close
        errno = 0;
        int error = 0;
        if (put_(bytes.data(), bytes.size(), file) != bytes.size())
            error = errno != 0 ? errno : ENOSPC; // short without a reason: Windows' way to say full
        errno = 0;
        if (std::fclose(file) != 0 && error == 0)
            error = errno != 0 ? errno : EIO;
        if (error != 0)
            return error;
        std::filesystem::rename(temporary, path, code); // replaces the old file
        return code ? (code == std::errc::no_space_on_device ? ENOSPC : EIO) : 0;
    }

    Put put_;
};
} // namespace r4_shader_prepare
