// R4's shader cache has one file per shader name, but in native mode two texts could ask for it: a
// skinned model used to set SKIN_n for pixel, geometry and tessellation shaders too. shader_compile
// now always uses SKIN_NONE for them (lead 492). That is only right while SKIN_n doesn't change their
// bytecode, which this tool proves for the shader files of one install.
//   r4_skins <shaders dir>    exit code 1 when any name differs
// Author: Claude Opus 5.6 (claude-opus-5-6).

#include "r4_shader_prepare.h"

#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "d3dcompiler.lib")

namespace
{
using Microsoft::WRL::ComPtr;
using Define = std::pair<std::string, std::string>;
std::map<std::string, std::string> texts; // lower-case path below shaders\, filled before the threads start

std::string key(std::string path)
{
    for (char& c : path)
        c = c == '/' ? '\\' : static_cast<char>(tolower(static_cast<unsigned char>(c)));
    return path;
}

struct Include final : ID3DInclude
{
    HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID, LPCVOID* data, UINT* bytes) override
    {
        auto found = texts.find("r3\\" + key(name));
        if (found == texts.end())
            found = texts.find(key(name));
        if (found == texts.end())
            return E_FAIL;
        *data = found->second.data();
        *bytes = static_cast<UINT>(found->second.size());
        return S_OK;
    }
    HRESULT __stdcall Close(LPCVOID) override { return S_OK; }
};

// The macros of addShaderDefines in r4.cpp: always set, then the ones an option adds.
const std::vector<Define> kAlways = {{"SMAP_size", "2048"}, {"FP16_FILTER", "1"}, {"FP16_BLEND", "1"}, {"USE_HWSMAP", "1"},
    {"USE_HWSMAP_PCF", "1"}, {"USE_BRANCHING", "1"}, {"USE_VTF", "1"}, {"USE_SOFT_WATER", "1"},
    {"USE_SOFT_PARTICLES", "1"}, {"GBUFFER_OPTIMIZATION", "1"}, {"SM_5", "1"}};
const std::vector<Define> kOptions = {{"USE_MBLUR", "1"}, {"USE_GTAO", "1"}, {"SSAO_QUALITY", "3"},
    {"SUN_SHAFTS_QUALITY", "3"}, {"SUN_QUALITY", "3"}, {"ALLOW_STEEPPARALLAX", "1"}, {"SSLR_ENABLED", "1"},
    {"SSFX_FOG", "1"}, {"SSFX_DEBAND", "1"}, {"SSFX_INDIRECT_LIGHT", "1"}, {"SSFX_BLOOM", "1"}, {"USE_ACES", "1"},
    {"SSFX_SHADOWS", "1"}, {"SSFX_SSS", "1"}, {"SSFX_INTER_GRASS", "1"}, {"SSFX_INTER_BRANCHES", "1"},
    {"SSFX_RAIN_QUALITY", "2"}, {"SSFX_POM_REFINE", "1"}, {"SSFX_TERRA_POM_REFINE", "1"}};
// What a new install starts with (R5SHADER lines of the 3f3 runs).
const std::vector<std::string> kDefaults = {"SUN_SHAFTS_QUALITY", "ALLOW_STEEPPARALLAX", "SSLR_ENABLED", "SSFX_FOG",
    "SSFX_BLOOM", "USE_ACES", "SSFX_INTER_GRASS", "SSFX_RAIN_QUALITY"};

struct Item
{
    r4_shader_prepare::Job job;
    std::string set;
    std::vector<Define> defines;
    unsigned sources{}; // different texts among SKIN_NONE and SKIN_0..4
    unsigned refused{}; // of those, not compiled
    bool different{};
};

void compare(Item& item)
{
    const std::string& source = texts.at("r3\\" + item.job.file + "." + item.job.ext);
    const std::string target = item.job.ext + "_5_0";
    std::map<std::string, std::string> done; // preprocessed text -> bytecode, empty when refused
    std::string unskinned; // SKIN_NONE's bytecode, which every other variant is compared with
    for (int skin = -1; skin <= 4; ++skin)
    {
        std::vector<D3D_SHADER_MACRO> macros;
        for (const char* option : item.job.options)
            macros.push_back({option, "1"});
        for (const Define& define : item.defines)
            macros.push_back({define.first.c_str(), define.second.c_str()});
        const std::string name = skin < 0 ? "SKIN_NONE" : "SKIN_" + std::to_string(skin);
        macros.push_back({name.c_str(), "1"});
        macros.push_back({});
        Include include;
        ComPtr<ID3DBlob> text, code, errors;
        std::string plain = "refused";
        if (SUCCEEDED(D3DPreprocess(source.data(), source.size(), "", macros.data(), &include, &text, &errors)))
            plain.assign(static_cast<const char*>(text->GetBufferPointer()), text->GetBufferSize());
        if (done.contains(plain))
            continue;
        errors.Reset();
        std::string& bytes = done[plain];
        if (SUCCEEDED(D3DCompile(source.data(), source.size(), "", macros.data(), &include, "main", target.c_str(),
                D3DCOMPILE_PACK_MATRIX_ROW_MAJOR, 0, &code, &errors)))
            bytes.assign(static_cast<const char*>(code->GetBufferPointer()), code->GetBufferSize());
        item.refused += bytes.empty();
        if (skin < 0)
            unskinned = bytes;
        item.different = item.different || bytes != unskinned;
    }
    item.sources = static_cast<unsigned>(done.size());
}

// The comparison must see a difference whichever text sorts first, and in the last variant alone.
bool selfTest()
{
    struct Case
    {
        const char* text;
        bool different;
        unsigned refused;
    };
    static constexpr Case cases[] = {
        {"float4 main() : SV_Target {\n#ifndef SKIN_NONE\nreturn 0;\n#else\nreturn 1;\n#endif\n}\n", true, 0},
        {"float4 main() : SV_Target {\n#ifndef SKIN_NONE\nreturn 1;\n#else\nreturn 0;\n#endif\n}\n", true, 0},
        {"float4 main() : SV_Target {\n#ifdef SKIN_4\nreturn 1;\n#else\nreturn 0;\n#endif\n}\n", true, 0},
        {"float4 main() : SV_Target {\n#ifdef SKIN_NONE\nreturn x;\n#else\nreturn 0;\n#endif\n}\n", true, 1},
        {"float4 main() : SV_Target {\n#ifdef SKIN_NONE\nreturn 0;\n#else\nreturn x;\n#endif\n}\n", true, 1},
        {"float4 main() : SV_Target {\n#ifdef SKIN_NONE\nreturn 1;\n#else\nreturn 0 + 1;\n#endif\n}\n", false, 0},
        {"float4 main() : SV_Target { return 1; }\n", false, 0},
    };
    bool good = true;
    for (const Case& test : cases)
    {
        texts["r3\\self_test.ps"] = test.text;
        Item item{{"self_test", "ps", "self_test"}, "self test", kAlways};
        compare(item);
        if (item.different != test.different || item.refused != test.refused)
        {
            std::printf("R4SKINS self test failed: different=%d refused=%u for\n%s", item.different, item.refused, test.text);
            good = false;
        }
    }
    texts.clear();
    return good;
}
} // namespace

int main(int argc, char** argv)
{
    if (argc < 2)
        return 1;
    if (!selfTest())
        return 1;
    const std::filesystem::path root = argv[1];
    std::vector<r4_shader_prepare::Job> jobs;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root))
    {
        if (!entry.is_regular_file())
            continue;
        std::ifstream in(entry.path(), std::ios::binary);
        std::string text(std::istreambuf_iterator<char>(in), {});
        if (text.starts_with("\xEF\xBB\xBF"))
            text.erase(0, 3);
        const std::string path = key(entry.path().lexically_relative(root).string());
        texts.emplace(path, std::move(text));
        if (path.starts_with("r3\\"))
            r4_shader_prepare::addFile(jobs, std::string_view(path).substr(3));
    }
    r4_shader_prepare::addTessellation(jobs);

    std::vector<Item> items;
    for (const std::string set : {"defaults", "all_on", "all_off"})
        for (const auto& job : jobs)
        {
            if (job.ext == "vs" || !texts.contains("r3\\" + job.file + "." + job.ext))
                continue; // a vertex shader has a name for each SKIN_n
            Item item{job, set, kAlways};
            for (const Define& option : kOptions)
                if (set == "all_on" || (set == "defaults" && std::ranges::find(kDefaults, option.first) != kDefaults.end()))
                    item.defines.push_back(option);
            items.push_back(std::move(item));
        }
    std::atomic<std::size_t> next{0};
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < (std::max)(1u, std::thread::hardware_concurrency()); ++i)
        threads.emplace_back([&] {
            for (std::size_t k; (k = next++) < items.size();)
                compare(items[k]);
        });
    for (std::thread& thread : threads)
        thread.join();

    unsigned several = 0, different = 0, refused = 0;
    for (const Item& item : items)
    {
        several += item.sources > 1;
        different += item.different;
        refused += item.refused == item.sources;
        if (item.different)
            std::printf("R4SKINS different %s.%s settings=%s\n", item.job.name.c_str(), item.job.ext.c_str(), item.set.c_str());
        else if (item.refused == item.sources && item.set == "defaults")
            std::printf("R4SKINS refused in every form %s.%s\n", item.job.name.c_str(), item.job.ext.c_str());
    }
    const bool good = different == 0 && !items.empty() && refused < items.size();
    std::printf("R4SKINS %s shaders=%zu settings=3 with_two_texts=%u different=%u refused=%u\n", good ? "PASS" : "FAIL",
        items.size(), several, different, refused);
    return good ? 0 : 1;
}
