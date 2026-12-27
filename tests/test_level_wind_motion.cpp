// Tests for level_wind_motion.h and level_wind_motion_shader.h. Author: Claude Opus 5.6 (Claude Code)
#include "mini_test.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../ogsr_engine/Include/level_wind_motion_shader.h"

#include <d3dcompiler.h>
#include <windows.h>
#include <wrl/client.h>

#include <limits>
#include <sstream>

#pragma comment(lib, "d3dcompiler.lib")

namespace
{
using Microsoft::WRL::ComPtr;

ComPtr<ID3DBlob> compile(const std::string& text, const char* entry, const char* profile, const D3D_SHADER_MACRO* defines)
{
    ComPtr<ID3DBlob> code, errors;
    const HRESULT hr = D3DCompile(text.data(), text.size(), "level_wind_motion", defines, nullptr, entry, profile,
        D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr))
        mini::Fail(__FILE__, __LINE__, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "D3DCompile failed");
    return code;
}

std::string disassemble(ID3DBlob* code)
{
    ComPtr<ID3DBlob> text;
    if (!code || FAILED(D3DDisassemble(code->GetBufferPointer(), code->GetBufferSize(), 0, nullptr, &text)))
        return {};
    return static_cast<const char*>(text->GetBufferPointer());
}

std::size_t count(const std::string& text, std::string_view word)
{
    std::size_t n = 0;
    for (auto at = text.find(word); at != std::string::npos; at = text.find(word, at + word.size()))
        ++n;
    return n;
}
} // namespace

TEST(LevelWindMotion, GrassSamplesTheWindForBothFramesAndReadsBothBenderSets)
{
    const auto text = level_wind_motion::grassSource();
    CHECK(compile(text, "PSMotion", "ps_5_0", nullptr));
    const auto code = disassemble(compile(text, "VSMotion", "vs_5_0", nullptr).Get());
    CHECK(count(code, "sample_l") == 2);
    CHECK(count(code, "\nloop") + count(code, " loop") >= 2);
    CHECK(code.find("cb2[") != std::string::npos);
    CHECK(code.find("cb0[r") != std::string::npos);
    CHECK(code.find("cb2[r") != std::string::npos);
}

TEST(LevelWindMotion, TreesSampleTheWindForBothFrames)
{
    const auto text = level_wind_motion::treeSource();
    for (const bool branch : {false, true})
    {
        const D3D_SHADER_MACRO defines[] = {{"LEVEL_SURFACE_DEFERRED", "1"},
            {branch ? "LEVEL_SURFACE_PIP_WIND_BRANCH" : "LEVEL_SURFACE_PIP_WIND_TRUNK", "1"}, {nullptr, nullptr}};
        CHECK(compile(text, "PSMotion", "ps_5_0", defines));
        const auto code = disassemble(compile(text, "VSMotion", "vs_5_0", defines).Get());
        CHECK(count(code, "sample_l") == (branch ? 4u : 0u));
        CHECK(code.find("cb1[") != std::string::npos);
        CHECK(code.find("cb2[") != std::string::npos);
    }
}

TEST(LevelWindMotion, RejectsNonFinitePreviousWords)
{
    level_wind_motion::Previous previous{};
    CHECK(level_wind_motion::valid(previous));
    previous.benders[31][3] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!level_wind_motion::valid(previous));
    previous.benders[31][3] = 0;
    previous.anim[2] = std::numeric_limits<float>::infinity();
    CHECK(!level_wind_motion::valid(previous));
    previous.anim[2] = 0;
    previous.velocity = std::numeric_limits<float>::quiet_NaN();
    CHECK(!level_wind_motion::valid(previous));
}
