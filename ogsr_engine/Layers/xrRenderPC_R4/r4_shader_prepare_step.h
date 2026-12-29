#pragma once
// Leads 484, 486 and 488. In native mode R4's shaders are still compiled, for their constants and input
// signatures, and the scope pass draws with the sight ones. R4 does that when a model first asks for
// one, which froze the game for up to 1.7 s. This step compiles all of them into R4's own disk cache
// while the level loads, inside a settings restart, or in the frame a setting changes shader text.
// The engine still creates each shader itself, later, from the cache.
//
// The tasks only read finished texts and cache files and call the D3D compiler: no engine state, no
// CLocatorAPI, no device object. The macros are read once, before the tasks start, and only the main
// thread writes files, after the last task ended.
// Every batch logs the frame it ran in, so a checker can tie it to the one change that asked for it
// (lead 491 A): the change runs in the same frame or the one before.
// Included once, by r4.cpp after shader_compile.
// Author: Claude Opus 5.6 (claude-opus-5-6).

#include <psapi.h>

#include <atomic>
#include <fstream>
#include <latch>
#include <map>
#include <memory>
#include <ranges>
#include <unordered_map>

namespace r4_shader_prepare_step
{
using Texts = std::unordered_map<std::string, std::string>; // lower-case path below shaders\, no BOM

inline std::string key(std::string_view path)
{
    std::string out(path);
    for (char& c : out)
        c = c == '/' ? '\\' : static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return out;
}

inline Texts readTexts()
{
    Texts out;
    FS_FileSet files;
    FS.file_list(files, fsgame::game_shaders, FS_ListFiles);
    for (const FS_File& file : files)
    {
        if (file.name.size() > 2 && file.name.ends_with(".s"))
            continue; // blender scripts, never part of a shader
        IReader* reader = FS.r_open(fsgame::game_shaders, file.name.c_str());
        if (!reader)
            continue;
        reader->skip_bom(file.name.c_str());
        out.emplace(key(file.name.c_str()), std::string(static_cast<const char*>(reader->pointer()), reader->elapsed()));
        FS.r_close(reader);
    }
    return out;
}

// The lookup order of `includer`, on the texts in memory.
class Include final : public ID3DInclude
{
    const Texts& texts_;

public:
    explicit Include(const Texts& texts) : texts_(texts) {}
    HRESULT __stdcall Open(D3D10_INCLUDE_TYPE, LPCSTR name, LPCVOID, LPCVOID* data, UINT* bytes) override
    {
        const std::string file = key(name);
        auto found = texts_.find("r3\\" + file);
        if (found == texts_.end())
            found = texts_.find(file);
        if (found == texts_.end())
            return E_FAIL;
        *data = found->second.data();
        *bytes = static_cast<UINT>(found->second.size());
        return S_OK;
    }
    HRESULT __stdcall Close(LPCVOID) override { return S_OK; }
};

using r4_shader_prepare::Result;

struct Work
{
    r4_shader_prepare::Job job;
    const std::string* source{};
    std::string cachePath;
    const char* entry = "main";
    std::string target;
    Result result = Result::NotCompiled;
    u32 crc{};
    float ms{};
    std::vector<std::uint8_t> code; // compiled, or a cached sight
};

struct Settings
{
    xr_vector<D3D_SHADER_MACRO> defines; // SKIN_NONE; ends with a null entry
    std::vector<std::string> smapSizes; // the first one is in defines
    DWORD flags{};
    Texts texts;
};

inline xr_vector<D3D_SHADER_MACRO> macros(const Work& work, const Settings& settings, const char* smapSize)
{
    static constexpr const char* skins[] = {"SKIN_0", "SKIN_1", "SKIN_2", "SKIN_3", "SKIN_4"};
    xr_vector<D3D_SHADER_MACRO> out;
    out.reserve(settings.defines.size() + work.job.options.size());
    for (const char* option : work.job.options)
        out.push_back({option, "1"});
    for (D3D_SHADER_MACRO macro : settings.defines)
    {
        if (macro.Name && work.job.skin >= 0 && !strcmp(macro.Name, "SKIN_NONE"))
            macro.Name = skins[work.job.skin];
        if (macro.Name && smapSize && !strcmp(macro.Name, "SMAP_size"))
            macro.Definition = smapSize;
        out.push_back(macro);
    }
    return out;
}

inline bool preprocess(const Work& work, const Settings& settings, const xr_vector<D3D_SHADER_MACRO>& defines, u32& crc)
{
    Include include(settings.texts);
    Microsoft::WRL::ComPtr<ID3DBlob> text, errors;
    if (FAILED(D3DPreprocess(work.source->data(), work.source->size(), "", defines.data(), &include, &text, &errors)))
        return false;
    crc = crc32(text->GetBufferPointer(), static_cast<u32>(text->GetBufferSize()));
    return true;
}

// Cached or Kept when the cache has the bytecode for this text.
inline Result findCached(Work& work, const Settings& settings)
{
    std::vector<std::uint8_t> file;
    if (std::ifstream in(work.cachePath, std::ios::binary | std::ios::ate); in)
    {
        file.resize(static_cast<std::size_t>(in.tellg()));
        in.seekg(0);
        in.read(reinterpret_cast<char*>(file.data()), static_cast<std::streamsize>(file.size()));
        if (!in)
            file.clear();
    }
    const auto crcOf = [](const void* data, u32 size) { return crc32(data, size); };
    if (const auto code = r4_shader_prepare::bytecode(file, work.crc, crcOf); !code.empty())
    {
        if (work.job.ext == "ps" && work.job.file.starts_with("3dss_reticle"))
            work.code.assign(code.begin(), code.end());
        return Result::Cached;
    }
    for (std::size_t i = 1; !file.empty() && i < settings.smapSizes.size(); ++i)
    {
        u32 other = 0;
        if (!preprocess(work, settings, macros(work, settings, settings.smapSizes[i].c_str()), other) || other == work.crc)
            break; // the size isn't in this shader
        if (!r4_shader_prepare::bytecode(file, other, crcOf).empty())
            return Result::Kept;
    }
    return Result::NotCompiled;
}

inline bool compile(Work& work, const Settings& settings, const xr_vector<D3D_SHADER_MACRO>& defines)
{
    Include include(settings.texts);
    Microsoft::WRL::ComPtr<ID3DBlob> code, errors;
    CTimer timer;
    timer.Start();
    // Not r5_shader::compile: these are R4's own shaders, counted in the line below, not misses.
    const HRESULT hr = D3DCompile(work.source->data(), work.source->size(), "", defines.data(), &include, work.entry,
        work.target.c_str(), settings.flags, 0, &code, &errors);
    work.ms = timer.GetElapsed_sec() * 1000.f;
    if (FAILED(hr))
        return false;
    const auto* bytes = static_cast<const std::uint8_t*>(code->GetBufferPointer());
    work.code.assign(bytes, bytes + code->GetBufferSize());
    return true;
}

inline void run(Work& work, const Settings& settings)
{
    // Built first: when this throws, the compiler was not called and the result is still NotCompiled.
    const auto defines = macros(work, settings, nullptr);
    r4_shader_prepare::resolve(work.result, [&] { return preprocess(work, settings, defines, work.crc); },
        [&] { return findCached(work, settings); }, [&] { return compile(work, settings, defines); });
}

inline std::size_t privateBytes()
{
    PROCESS_MEMORY_COUNTERS_EX memory{sizeof(memory)};
    K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory));
    return memory.PrivateUsage;
}

inline void raise(std::atomic<std::size_t>& peak, std::size_t value)
{
    for (std::size_t old = peak.load(); old < value && !peak.compare_exchange_weak(old, value);)
        ;
}
// Shared with the tasks: one that starts late finds no work left and only drops its reference.
struct Batch
{
    explicit Batch(std::vector<Work>&& jobs) : work(std::move(jobs)), left(static_cast<std::ptrdiff_t>(work.size())) {}

    ShaderMacroText macroText; // settings.defines points into it
    Settings settings;
    std::vector<Work> work;
    std::atomic<std::size_t> next{0};
    std::atomic<std::size_t> peak{0};
    std::latch left;

    void take()
    {
        for (std::size_t i; (i = next.fetch_add(1)) < work.size(); left.count_down())
        {
            try
            {
                run(work[i], settings);
            }
            catch (const std::exception&)
            {
                // The result says how far it came; the engine compiles it when it is needed.
            }
            if (work[i].result == Result::Compiled)
                raise(peak, privateBytes());
        }
    }
};

// The sight shaders are also drawn with, so their pipelines are built here, in line. The bytecode
// stays: a new device or a new texture detail bias replaces the prepared objects, and the sights are
// then built again without a compile (lead 491 E).
struct Sights
{
    std::map<std::string, std::vector<std::uint8_t>> code;
    unsigned generation = 0; // of the prepared objects these were built for

    void build()
    {
        generation = r5::preparedGeneration();
        if (generation == 0)
            return;
        for (const auto& [name, bytes] : code)
        {
            CTimer timer;
            timer.Start();
            const HRESULT hr = r5::prepareReticleShader((name + ".ps").c_str(), bytes.data(), bytes.size());
            if (hr != S_FALSE)
                Msg("%s R5SIGHTS prepared %s ms=%.0f hr=0x%08x frame=%u play=%d", FAILED(hr) ? "!" : "*", name.c_str(),
                    timer.GetElapsed_sec() * 1000.f, static_cast<unsigned>(hr), Device.dwFrame, r5_timing::state().play);
        }
    }
};
} // namespace r4_shader_prepare_step

void CRender::prepareShaders(const char* reason)
{
    using namespace r4_shader_prepare_step;
    // -r5_shader_off keeps what 3e did, and without the disk cache there is nothing to prepare.
    if (!HW.nativeOnly || !ps_r2_ls_flags_ext.test(R2FLAGEXT_SHADER_CACHE) || r5_shader::builtIn().count() == 0)
        return;

    // Everything that decides the text of a shader. Called every frame, so nothing else happens
    // before this comparison.
    ShaderMacroText macroText;
    xr_vector<D3D_SHADER_MACRO> defines;
    defines.reserve(50);
    addShaderDefines(defines, macroText, o.lights_smapsize, -1);
    static std::string prepared;
    std::string now = o.dx11_enable_tessellation ? "tess;" : ";";
    if (ps_r2_ls_flags_ext.test(R2FLAGEXT_SHADER_DBG))
        now += "debug;";
    for (const D3D_SHADER_MACRO& macro : defines)
        ((now += macro.Name) += '=') += macro.Definition, now += ';';
    static Sights sights;
    if (now == prepared)
    {
        if (sights.generation != r5::preparedGeneration())
            sights.build();
        return;
    }
    prepared = std::move(now);

    r5_timing::Span span("r4_shaders", reason);
    CTimer timer;
    timer.Start();
    const std::size_t before = privateBytes();

    Texts texts = readTexts();
    std::vector<r4_shader_prepare::Job> jobs;
    unsigned files = 0;
    for (const auto& [path, source] : texts)
    {
        const std::size_t old = jobs.size();
        if (path.starts_with("r3\\"))
            r4_shader_prepare::addFile(jobs, std::string_view(path).substr(3));
        files += jobs.size() != old;
    }
    if (o.dx11_enable_tessellation)
        r4_shader_prepare::addTessellation(jobs);

    // The flags, targets and file names of CreateShader, _CreateVS, _CreatePS and shader_compile.
    DWORD flags = D3DCOMPILE_PACK_MATRIX_ROW_MAJOR;
    if (ps_r2_ls_flags_ext.test(R2FLAGEXT_SHADER_DBG))
        flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
    std::vector<Work> work;
    work.reserve(jobs.size());
    for (r4_shader_prepare::Job& job : jobs)
    {
        const auto source = texts.find("r3\\" + job.file + "." + job.ext);
        if (source == texts.end())
            continue; // a tessellation name without a file
        Work item;
        item.target = job.ext + "_5_0";
        if ((job.ext == "vs" || job.ext == "ps") && source->second.find("main_" + job.ext + "_4_1") != std::string::npos)
        {
            item.target = job.ext + "_4_1";
            item.entry = job.ext == "vs" ? "main_vs_4_1" : "main_ps_4_1";
        }
        string_path file, folder;
        xr_strconcat(file, "shaders_cache\\", job.name.c_str(), ".", job.ext.c_str());
        FS.update_path(folder, fsgame::app_data_root, file);
        sprintf_s(file, "%s\\%s-%s-%x", folder, item.entry, item.target.c_str(), flags);
        item.cachePath = _strlwr(file);
        item.job = std::move(job);
        work.push_back(std::move(item));
    }
    if (work.empty())
        return;

    const auto batch = std::make_shared<Batch>(std::move(work));
    batch->macroText = macroText;
    defines.clear();
    addShaderDefines(defines, batch->macroText, o.lights_smapsize, -1);
    defines.emplace_back(nullptr, nullptr);
    batch->settings = {std::move(defines), {}, flags, std::move(texts)};
    batch->settings.smapSizes.push_back(std::to_string(o.lights_smapsize));
    for (const u32 size : {o.sun_cascades_smapsize[0], o.sun_cascades_smapsize[1], o.sun_cascades_smapsize[2], o.rain_smapsize})
        if (std::string name = std::to_string(size); std::ranges::find(batch->settings.smapSizes, name) == batch->settings.smapSizes.end())
            batch->settings.smapSizes.push_back(std::move(name));
    for (Work& item : batch->work)
        item.source = &batch->settings.texts.find("r3\\" + item.job.file + "." + item.job.ext)->second;
    raise(batch->peak, privateBytes());
    const float read = timer.GetElapsed_sec() * 1000.f;

    // This thread works too, so a busy pool only makes the step slower.
    const unsigned tasks = TTAPI->get_num_threads();
    for (unsigned i = 0; i < tasks; ++i)
        TTAPI->submit_detach([batch] { batch->take(); });
    batch->take();
    batch->left.wait();
    const float compiled = timer.GetElapsed_sec() * 1000.f;

    r4_shader_prepare::Counts count;
    float cpu = 0.f;
    const Work* longest = nullptr;
    std::string failed;
    r4_shader_prepare::CacheWriter writer;
    for (Work& item : batch->work)
    {
        count.add(item.result);
        cpu += item.ms;
        if (item.result == Result::Refused || item.result == Result::NotCompiled)
            ((failed += ' ') += item.job.name) += "." + item.job.ext;
        if (item.result != Result::Compiled)
            continue;
        if (!longest || item.ms > longest->ms)
            longest = &item;
        const u32 head[2] = {item.crc, crc32(item.code.data(), static_cast<u32>(item.code.size()))};
        std::vector<std::uint8_t> file(sizeof(head) + item.code.size());
        std::memcpy(file.data(), head, sizeof(head));
        std::memcpy(file.data() + sizeof(head), item.code.data(), item.code.size());
        if (writer.write(item.cachePath, file))
            FS.file_written(item.cachePath.c_str());
    }
    const float written = timer.GetElapsed_sec() * 1000.f;
    // attempted: calls that reached the compiler, compiled plus failed.
    Msg("* R5R4SHADERS reason=%s frame=%u play=%d files=%u shaders=%zu cached=%u kept=%u attempted=%u compiled=%u failed=%u "
        "before_compiler=%u written=%u threads=%u ms=%.0f read_ms=%.0f compile_ms=%.0f write_ms=%.0f cpu_ms=%.0f longest=%s:%.0f memory_mb=%zu "
        "peak_mb=%zu",
        reason, Device.dwFrame, r5_timing::state().play, files, batch->work.size(), count.cached, count.kept,
        count.attempted(), count.compiled, count.refused, count.notCompiled, writer.written, tasks + 1, written, read, compiled - read, written - compiled, cpu,
        longest ? longest->job.name.c_str() : "-", longest ? longest->ms : 0.f, before >> 20, batch->peak.load() >> 20);
    if (writer.failed != 0)
        Msg("! R4 shader cache: %u files not written, %u of them not tried after a full disk; first %s: %s",
            writer.failed + writer.untried, writer.untried, writer.firstPath.c_str(), writer.firstError.c_str());
    if (!failed.empty() && r5_diag_gate::has("-r5_diag"))
        Msg("R4 shader files the compiler refuses:%s", failed.c_str());

    for (Work& item : batch->work)
        if (!item.code.empty() && item.job.ext == "ps" && item.job.file.starts_with("3dss_reticle"))
            sights.code[item.job.name] = std::move(item.code);
    sights.build();
}
