// Makes the built-in shader file (leads 470, 471 B and 474).
// The renderer's own pass headers are compiled into this tool and their own pipeline functions run
// on a software (WARP) device over their whole input range. Every compiler request they make is
// recorded, so the list of shaders comes from the code and is never written by hand.
//
//   r5_shaders make <file.bin> <list.txt> <source root>    write both files
//   r5_shaders check <file.bin> <source root>              compile again, compare byte for byte
//   r5_shaders pipelines [nocache]                         pipeline creation times on the real GPU
//
// Behind these, make.cmd passes the switches of the packaged start command: the passes read them
// from the command line and some of them change shader text.
//
// Exit code 0 = good, 1 = difference or failure. Author: Claude Opus 5.6 (claude-opus-5-6).

#ifndef NOMINMAX
#define NOMINMAX
#endif
// Standard and system headers first: "private" is opened below for the pass headers only.
#include <algorithm>
#include <any>
#include <array>
#include <atomic>
#include <bit>
#include <bitset>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <queue>
#include <regex>
#include <set>
#include <source_location>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

#include <windows.h>
#include <shellapi.h>
#include <d3d11.h>
#include <d3d11on12.h>
#include <d3d11shader.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <d3d12shader.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "dxguid.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "version.lib")

#define R5_SHADER_TOOL
#include "call_scan.h"
#include "../../ogsr_engine/Include/r5_shader.h"

#define private public
#define protected public
#include "../../ogsr_engine/Include/level_ui.h"
#include "../../ogsr_engine/Layers/xrRenderDX10/r5_native_ui.h"
#include "../../ogsr_engine/Layers/xrRenderDX10/r5_level_draw.h"
#include "../../ogsr_engine/Layers/xrRenderDX10/r5_native_draw.h"
#include "../../ogsr_engine/Layers/xrRenderDX10/r5_native_level_draw.h"
#include "../../ogsr_engine/Layers/xrRenderDX10/r5_native_live.h"
#undef private
#undef protected

using Microsoft::WRL::ComPtr;

// What the renderer gets from the engine.
namespace r5_audit
{
bool nativeOnlyRequested() { return true; } // the packaged start command
} // namespace r5_audit
namespace r5_timing
{
Span::Span(const char* category, const char*, Kind kind) noexcept : category_(category), start_(0), kind_(kind), open_(false) {}
double Span::stop() noexcept { return 0.0; }
Span::~Span() {}
State state() noexcept { return {}; }
void countShader(bool) noexcept {}
void log(const char*) noexcept {}
} // namespace r5_timing

namespace
{
struct Shader
{
    std::vector<std::uint8_t> code;
    std::string family, site, entry, target, defines;
    unsigned flags = 0;
    double ms = 0.0;
};

std::map<r5_shader_pack::Digest, Shader> shaders;
std::set<std::string> sites;
std::string family;
std::string failure;
unsigned requests = 0;
unsigned pipelines = 0;
double pipelineMs = 0.0, slowestMs = 0.0;
std::string slowest;
bool printPipelines = false;

double msSince(std::chrono::steady_clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}
} // namespace

namespace r5_shader
{
HRESULT compile(LPCVOID source, SIZE_T bytes, LPCSTR name, const D3D_SHADER_MACRO* defines, ID3DInclude* include,
    LPCSTR entry, LPCSTR target, UINT flags1, UINT flags2, ID3DBlob** code, ID3DBlob** errors,
    const std::source_location site) noexcept
{
    const auto start = std::chrono::steady_clock::now();
    const HRESULT hr = D3DCompile(source, bytes, name, defines, include, entry, target, flags1, flags2, code, errors);
    const double ms = msSince(start);
    ++requests;
    const std::string where = std::string(fileName(site.file_name())) + ":" + std::to_string(site.line());
    sites.insert(where);
    if (FAILED(hr) || !code || !*code || include)
    {
        failure = "compile failed at " + where + " " + (entry ? entry : "-");
        return FAILED(hr) ? hr : E_FAIL;
    }
    std::vector<r5_shader_pack::Define> pairs;
    std::string list;
    for (const D3D_SHADER_MACRO* macro = defines; macro && macro->Name; ++macro)
    {
        pairs.push_back({macro->Name, macro->Definition});
        list += (list.empty() ? "" : ";") + std::string(macro->Name) + "=" + (macro->Definition ? macro->Definition : "");
    }
    const auto* first = static_cast<const std::uint8_t*>((*code)->GetBufferPointer());
    Shader made{{first, first + (*code)->GetBufferSize()}, family, where, entry, target, list, flags1, ms};
    const auto key = r5_shader_pack::key({{static_cast<const char*>(source), bytes}, name, pairs, entry, target, flags1, flags2});
    const auto [at, fresh] = shaders.try_emplace(key, std::move(made));
    if (!fresh && at->second.code != std::vector<std::uint8_t>(first, first + (*code)->GetBufferSize()))
        failure = "the compiler gave two results for one input at " + where;
    return hr;
}

HRESULT graphicsPipeline(ID3D12Device* device, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* desc, REFIID riid,
    void** pipeline, const std::source_location site) noexcept
{
    const auto start = std::chrono::steady_clock::now();
    const HRESULT hr = device->CreateGraphicsPipelineState(desc, riid, pipeline);
    const double ms = msSince(start);
    ++pipelines;
    pipelineMs += ms;
    const std::string where = std::string(fileName(site.file_name())) + ":" + std::to_string(site.line());
    if (ms > slowestMs)
    {
        slowestMs = ms;
        slowest = where;
    }
    if (printPipelines)
        std::printf("PIPELINE %-22s %-40s ms=%.2f vs=%zu ps=%zu\n", family.c_str(), where.c_str(), ms,
            desc->VS.BytecodeLength, desc->PS.BytecodeLength);
    if (FAILED(hr))
        failure = "pipeline failed at " + where;
    return hr;
}
} // namespace r5_shader

namespace
{
template <class Run>
void run(const char* name, Run body)
{
    family = name;
    const HRESULT hr = body();
    if (FAILED(hr) && failure.empty())
        failure = std::string(name) + " failed";
}

// Every pass, over every value its pipeline functions take in the packaged native-only mode.
void runAll(ID3D12Device* device)
{
    using namespace r5::native;
    using namespace r5_reticle;
    auto& textures = level_texture::instance();
    textures.ready = true;
    textures.sampler.anisotropy = 16;
    textures.sampler.mipBias = 0.0f;
    // Formats and sampler values change the pipeline, never the shader.
    const DXGI_FORMAT output = DXGI_FORMAT_R8G8B8A8_UNORM;
    const DXGI_FORMAT scene = DXGI_FORMAT_R16G16B16A16_FLOAT;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator));
    device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list));

    const auto live = [&](auto step) {
        auto pass = std::make_unique<LevelLive>();
        pass->outputFormat_ = output;
        return step(*pass);
    };
    run("grade", [&] {
        return live([&](LevelLive& pass) {
            HRESULT hr = S_OK;
            for (int i = 0; i < 32 && SUCCEEDED(hr); ++i)
                hr = pass.ensureGrade(device, i & 1, i & 2, i & 4, i & 8, i & 16);
            for (int i = 0; i < 16 && SUCCEEDED(hr); ++i) // ss_manowar's variants
                hr = pass.ensureGrade(device, i & 1, i & 2, true, i & 4, i & 8, true);
            return hr;
        });
    });
    run("temporal", [&] { return live([&](LevelLive& pass) { return pass.ensureTemporal(device); }); });
    run("exposure", [&] { return live([&](LevelLive& pass) { return pass.ensureExposure(device); }); });
    run("pip", [&] { return live([&](LevelLive& pass) { return pass.ensurePip(device); }); });
    run("lens", [&] { return live([&](LevelLive& pass) { return pass.ensureLens(device); }); });
    run("post", [&] { return live([&](LevelLive& pass) { return pass.ensurePost(device); }); });
    run("velocity", [&] { return live([&](LevelLive& pass) { return pass.ensureVelocity(device); }); });
    run("diagnostic", [&] { return live([&](LevelLive& pass) { return pass.ensurePipeline(device); }); });

    run("reticle", [&] {
        using Pass = ReticlePass<2>;
        using Variant = Pass::PipelineVariant;
        auto pass = std::make_unique<Pass>();
        HRESULT hr = S_OK;
        for (const Variant v : {Variant::Generic, Variant::LensLayers, Variant::LensDisplay, Variant::PsoPupil})
            if (SUCCEEDED(hr))
                hr = pass->ensurePipeline(device, output, v);
        return hr;
    });
    run("reticle_r4", [&] { return std::make_unique<R4Reticle>()->ensureShared(device); });
    run("scope_depth", [&] { return std::make_unique<ScopeDepthPass>()->ensurePipeline(device); });
    run("thermal", [&] {
        ThermalResolve resolve;
        HRESULT hr = resolve.prepare(device);
        for (auto mode : {ScopeDepthPass::Mode::ThermalPrime, ScopeDepthPass::Mode::ThermalRestore})
            if (SUCCEEDED(hr))
                hr = ScopeDepthPass(mode).ensurePipeline(device);
        return hr;
    });
    run("deferred", [&] { return std::make_unique<DeferredPass>()->ensure(device); });
    run("weather", [&] { return std::make_unique<WeatherPass>()->ensure(device); });
    run("distortion", [&] { return std::make_unique<DistortionPass>()->prepare(device); });
    run("forward", [&] { return std::make_unique<ForwardPass>()->prepare(device); });
    run("water", [&] { return std::make_unique<WaterPipeline>()->prepare(device); });
    run("particles", [&] {
        auto pass = std::make_unique<ParticlePass>();
        HRESULT hr = pass->prepare(device);
        return FAILED(hr) ? hr : pass->prepareHeat();
    });
    run("wallmark", [&] { return std::make_unique<WallmarkPass>()->prepare(device); });
    run("dynamic_wallmark", [&] { return std::make_unique<DynamicWallmarkPass>()->ensure(device, 16, 0.0f); });
    run("emissive", [&] { return std::make_unique<EmissivePipeline>()->prepare(device); });
    run("transparent", [&] {
        auto pass = std::make_unique<TransparentPipeline>();
        HRESULT hr = pass->prepare(device);
        ID3D12PipelineState* state = nullptr;
        for (UINT skin : {0u, 1u})
            if (SUCCEEDED(hr))
                hr = pass->heatPso(skin, state);
        return hr;
    });
    run("meadow", [&] { return std::make_unique<MeadowPipeline>()->prepare(device); });
    run("shadow", [&] {
        auto pass = std::make_unique<ShadowPipeline>();
        const HRESULT hr = pass->prepare(device);
        return FAILED(hr) ? hr : pass->prepareLocal(device);
    });
    run("shadow_model", [&] { return std::make_unique<ShadowModelPipeline>()->prepare(device); });
    run("shadow_tree", [&] { return std::make_unique<ShadowTreePipeline>()->prepare(device); });
    run("wind_motion", [&] { return std::make_unique<WindMotion>()->ensure(device); });
    run("cones", [&] { return std::make_unique<ConePass>()->ensure(device); });
    run("volumetric", [&] { return std::make_unique<VolumetricCombine>()->ensure(device); });
    run("ssr", [&] { return std::make_unique<SsrPass>()->ensure(device); });
    run("wet", [&] { return std::make_unique<WetPass>()->ensure(device); });
    run("puddle", [&] { return std::make_unique<PuddlePass>()->ensure(device); });
    run("world_ui", [&] { return std::make_unique<WorldUiPass>()->ensure(device, output); });
    run("storm", [&] { return std::make_unique<StormPass>()->ensure(device, scene); });
    run("post_pp", [&] { return std::make_unique<PostPpPass<2>>()->ensure(device, output); });
    run("post_dof", [&] { return std::make_unique<PostDofPass<2>>()->ensurePipeline(device); });
    run("post_blur", [&] { return std::make_unique<PostBlurPass<2>>()->ensurePipeline(device); });
    run("post_shafts", [&] { return std::make_unique<PostShaftsPass<2>>()->ensurePipeline(device); });
    run("volumetric", [&] { return std::make_unique<VolumetricCombine>()->ensure(device); });
    run("sun_volume", [&] { return std::make_unique<SunVolumePass>()->ensure(device); });
    run("post_manowar", [&] {
        const HRESULT hr = std::make_unique<PostManowarPass<2>>()->ensurePipeline(device);
        return FAILED(hr) ? hr : PostBloom<2>::prepareManowar(device);
    });
    run("bloom", [&] {
        using Pass = PostBloom<2>;
        HRESULT hr = S_OK;
        for (const Pass::Stage stage : {Pass::Stage::map, Pass::Stage::mapShafts, Pass::Stage::build,
                 Pass::Stage::downsample, Pass::Stage::upsample, Pass::Stage::combine})
        {
            Pass::Pipeline pipeline;
            if (SUCCEEDED(hr))
                hr = Pass::ensurePipeline(device, pipeline, stage);
        }
        return hr;
    });
    run("flare", [&] {
        HRESULT hr = S_OK;
        for (const FlareMode mode : {FlareMode::Gradient, FlareMode::SunAdditive, FlareMode::SunOpaque})
            if (SUCCEEDED(hr))
                hr = std::make_unique<FlarePass>(mode)->ensure(device, scene);
        return hr;
    });
    run("ui", [&] { return std::make_unique<NativeUi>()->ensurePipeline(device, output); });
    run("draw", [&] { return std::make_unique<Draw>()->init(device); });
    run("diagnostic", [&] { return std::make_unique<LevelDiagnostic>()->ensurePipeline(device); });
    run("surface", [&] {
        // The first frames of a level can come before the deferred inputs: both forms are needed.
        HRESULT hr = std::make_unique<LevelSurface>()->ensurePipelines(device, false);
        auto pass = std::make_unique<LevelSurface>();
        if (SUCCEEDED(hr))
            hr = pass->ensurePipelines(device, true);
        return FAILED(hr) ? hr : pass->ensurePipWindPipelines(device);
    });
    run("rigid", [&] {
        auto legacy = std::make_unique<RigidPass>();
        legacy->mode_ = RigidPass::Mode::Legacy;
        return legacy->ensure(device);
    });
    run("skin", [&] {
        auto legacy = std::make_unique<SkinPass>();
        legacy->mode_ = SkinPass::Mode::Legacy;
        return legacy->ensure(device);
    });
    run("rigid", [&] {
        auto pass = std::make_unique<RigidPass>();
        pass->mode_ = RigidPass::Mode::Deferred;
        HRESULT hr = pass->ensureModel(device);
        if (SUCCEEDED(hr))
            hr = pass->ensureVelocity(device);
        return FAILED(hr) ? hr : pass->selectWorldLensDepth(device, list.Get());
    });
    run("skin", [&] {
        auto pass = std::make_unique<SkinPass>();
        pass->mode_ = SkinPass::Mode::Deferred;
        ComPtr<ID3D12PipelineState> world, hud;
        HRESULT hr = pass->ensureModel(device);
        if (SUCCEEDED(hr))
            hr = pass->ensureVelocity(device, false, world);
        if (SUCCEEDED(hr))
            hr = pass->ensureVelocity(device, true, hud);
        return FAILED(hr) ? hr : pass->ensurePnVelocity(device);
    });
}

ComPtr<ID3D12Device> makeDevice(bool software)
{
    ComPtr<IDXGIFactory6> factory;
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<ID3D12Device> device;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
        return {};
    if (software)
        factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter));
    else
        factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter));
    if (adapter)
        D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device));
    return device;
}

std::string compilerVersion()
{
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(GetModuleHandleW(L"d3dcompiler_47.dll"), path, MAX_PATH);
    DWORD unused = 0;
    std::vector<std::byte> data(GetFileVersionInfoSizeW(path, &unused));
    VS_FIXEDFILEINFO* info = nullptr;
    UINT size = 0;
    if (data.empty() || !GetFileVersionInfoW(path, 0, static_cast<DWORD>(data.size()), data.data()) ||
        !VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &size))
        return "unknown";
    char text[r5_shader_pack::kCompilerBytes];
    std::snprintf(text, sizeof(text), "%u.%u.%u.%u", unsigned(HIWORD(info->dwFileVersionMS)),
        unsigned(LOWORD(info->dwFileVersionMS)), unsigned(HIWORD(info->dwFileVersionLS)),
        unsigned(LOWORD(info->dwFileVersionLS)));
    return text;
}

std::string readText(const std::filesystem::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

// Every call of the shared function in the source must have been reached by runAll, or be named here
// with its exact number of calls. D3DCompile itself is used in two places only.
bool sitesCovered(const std::filesystem::path& root)
{
    struct Reason
    {
        std::string_view text;
        unsigned calls;
    };
    static const std::map<std::string, Reason> excluded = {
        {"dx11_dlssg_bridge.cpp", {"DLSS-G bridge, D3D11 only", 1}},
        {"imgui_impl_dx11.cpp", {"in-game editor, stops native-only", 2}},
        {"r5_compose.cpp", {"hybrid composition, not native-only", 2}},
        {"r5_yard11.cpp", {"diagnostic scene", 2}},
        {"r5_yard12.cpp", {"diagnostic scene", 2}},
        {"r4.cpp", {"R4's own shader files, with their disk cache", 1}},
        {"r4_level_diagnostic.h", {"D3D11 reference pictures for diagnostics", 7}},
        {"r4_rigid.h", {"D3D11 reference pictures for diagnostics", 2}},
        {"r4_skin.h", {"D3D11 reference pictures for diagnostics", 2}},
        {"r4_ui.h", {"D3D11 reference pictures for diagnostics", 2}},
    };
    static const std::map<std::string, Reason> direct = {
        {"r5_shader.h", {"the shared function", 1}},
        {"r4_shader_prepare_step.h", {"R4 shader cache step (lead 486), with its own log line", 1}},
    };
    std::map<std::string, unsigned> missing, compilers;
    bool good = true;
    unsigned found = 0;
    for (const auto& file : std::filesystem::recursive_directory_iterator(root / "ogsr_engine"))
    {
        const auto extension = file.path().extension();
        if (!file.is_regular_file() ||
            (extension != ".h" && extension != ".cpp" && extension != ".hpp" && extension != ".inl" && extension != ".c"))
            continue;
        const std::string name = file.path().filename().string();
        const std::string code = call_scan::codeOnly(readText(file.path()));
        for (const char* compiler : {"D3DCompile", "D3DCompile2", "D3DCompileFromFile", "D3DX11CompileFromFile", "DxcCreateInstance"})
            if (const auto lines = call_scan::uses(code, compiler); !lines.empty())
                compilers[name] += static_cast<unsigned>(lines.size());
        if (name == "r5_shader.h")
            continue;
        for (const unsigned line : call_scan::uses(code, "r5_shader::compile"))
        {
            ++found;
            if (!sites.contains(name + ":" + std::to_string(line)))
                ++missing[name];
        }
    }
    const auto compare = [&](const char* what, const std::map<std::string, unsigned>& seen,
                             const std::map<std::string, Reason>& allowed) {
        for (const auto& [name, count] : seen)
        {
            const auto reason = allowed.find(name);
            const bool known = reason != allowed.end() && reason->second.calls == count;
            std::printf("SITE %s: %s calls=%u %s\n", what, name.c_str(), count,
                known ? std::string(reason->second.text).c_str() : "UNEXPECTED");
            good = good && known;
        }
        for (const auto& [name, reason] : allowed)
            if (!seen.contains(name))
            {
                std::printf("SITE %s: %s calls=0 expected=%u UNEXPECTED\n", what, name.c_str(), reason.calls);
                good = false;
            }
    };
    compare("not reached", missing, excluded);
    compare("direct compiler call", compilers, direct);
    std::printf("SITE calls=%u reached=%zu\n", found, sites.size());
    return good && found >= sites.size() && found > 0;
}

int make(const char* file, const char* list, const char* root)
{
    std::vector<r5_shader_pack::Entry> entries;
    std::ostringstream text;
    text << "# Built-in native shaders, made by tools/r5_shaders. Do not edit.\n# compiler " << compilerVersion()
         << "\n# family site entry target flags defines bytes sha256(input)\n";
    std::vector<std::string> rows;
    for (const auto& [key, shader] : shaders)
    {
        entries.emplace_back(key, shader.code);
        char flags[16];
        std::snprintf(flags, sizeof(flags), "%x", shader.flags);
        // Without line numbers: the list then changes only when a shader does.
        rows.push_back(shader.family + " " + shader.site.substr(0, shader.site.find(':')) + " " + shader.entry + " " +
            shader.target + " " + flags + " " + (shader.defines.empty() ? "-" : shader.defines) + " " +
            std::to_string(shader.code.size()) + " " + r5_shader_pack::hex(key));
    }
    std::sort(rows.begin(), rows.end());
    for (const std::string& row : rows)
        text << row << "\n";
    const auto bytes = r5_shader_pack::write(entries, compilerVersion());
    if (bytes.empty() || !sitesCovered(root))
        return 1;
    std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    std::ofstream(list, std::ios::binary) << text.str();
    std::printf("MADE shaders=%zu bytes=%zu compiler=%s\n", shaders.size(), bytes.size(), compilerVersion().c_str());
    return 0;
}

int check(const char* file, const char* root)
{
    const std::string bytes = readText(file);
    const r5_shader_pack::Pack pack({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
    unsigned missing = 0, different = 0;
    for (const auto& [key, shader] : shaders)
    {
        const auto code = pack.find(key);
        const bool same = code.size() == shader.code.size() && std::equal(code.begin(), code.end(), shader.code.begin());
        missing += code.empty();
        different += !code.empty() && !same;
        if (!same)
            std::printf("CHECK %s: %s %s %s %s\n", code.empty() ? "missing" : "different", shader.family.c_str(),
                shader.site.c_str(), shader.entry.c_str(), shader.defines.c_str());
    }
    const bool covered = sitesCovered(root);
    const bool same = pack.count() == shaders.size() && missing == 0 && different == 0 && covered;
    std::printf("CHECK %s file=%zu code=%zu missing=%u different=%u sites=%s compiler_file=%s compiler_now=%s\n",
        same ? "PASS" : "FAIL", pack.count(), shaders.size(), missing, different, covered ? "ok" : "FAIL",
        std::string(pack.compiler()).c_str(), compilerVersion().c_str());
    return same ? 0 : 1;
}
} // namespace

int main(int argc, char** argv)
{
    const std::string mode = argc > 1 ? argv[1] : "";
    const bool timing = mode == "pipelines";
    for (const std::string_view name : r5_diag_gate::kAllowed)
        if (name != r5_diag_gate::kDiag && name != r5_diag_gate::kFrameLog && !r5_diag_gate::has(name.data()))
        {
            std::printf("switch of the packaged start command missing: %s\n", name.data());
            return 1;
        }
    if (!(mode == "make" && argc > 5) && !(mode == "check" && argc > 4) && !timing)
    {
        std::printf("r5_shaders make <file.bin> <list.txt> <source root> | check <file.bin> <source root> | pipelines [nocache]\n");
        return 1;
    }
    const ComPtr<ID3D12Device> device = makeDevice(!timing);
    if (!device)
    {
        std::printf("no device\n");
        return 1;
    }
    if (timing && std::string_view(argv[2]) == "nocache")
    {
        // This device only: no lookups in and no writes to the driver's cache. Needs developer mode.
        ComPtr<ID3D12Device9> modern;
        HRESULT hr = device.As(&modern);
        for (const auto kind : {D3D12_SHADER_CACHE_KIND_FLAG_IMPLICIT_D3D_CACHE_FOR_DRIVER,
                 D3D12_SHADER_CACHE_KIND_FLAG_IMPLICIT_D3D_CONVERSIONS, D3D12_SHADER_CACHE_KIND_FLAG_IMPLICIT_DRIVER_MANAGED})
        {
            if (modern)
                hr = modern->ShaderCacheControl(kind, D3D12_SHADER_CACHE_CONTROL_FLAG_DISABLE);
            std::printf("CACHE kind=%d off hr=%08x\n", int(kind), unsigned(hr));
        }
    }
    printPipelines = timing;
    runAll(device.Get());
    if (!failure.empty())
    {
        std::printf("FAILED %s\n", failure.c_str());
        return 1;
    }
    std::printf("RUN requests=%u shaders=%zu pipelines=%u pipeline_ms=%.0f slowest_ms=%.1f %s\n", requests, shaders.size(),
        pipelines, pipelineMs, slowestMs, slowest.c_str());
    return timing ? 0 : mode == "make" ? make(argv[2], argv[3], argv[4]) : check(argv[2], argv[3]);
}
