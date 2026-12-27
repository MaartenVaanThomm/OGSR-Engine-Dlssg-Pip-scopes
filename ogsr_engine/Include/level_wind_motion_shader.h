#pragma once

// level_wind_motion_shader.h: draws grass and moving trees into the native
// velocity target with this frame's and last frame's wind.
//
// R4 bends every grass, trunk and branch vertex twice, with this frame's and
// last frame's wind, and writes the difference as motion. The native G-buffer
// shaders bend it once. The motion shaders here are built from the text of
// those G-buffer shaders: one copy as it is, so the position matches the depth
// they left, and one copy with last frame's inputs renamed in.
//
// Author: Claude Opus 5.6 (Claude Code)

#include "level_gbuffer_shader.h"
#include "level_meadow_shader.h"
#include "level_object_velocity_shader.h"
#include "level_surface_shader.h"
#include "level_wind_motion.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace level_wind_motion
{

// b2 of the motion shaders.
struct Constants
{
    float vp[16]{};
    float wind[4]{}; // direction, velocity, minimum speed (as MeadowConstants.wind)
    float anim[4]{};
    float benders[32][4]{};
};
static_assert(sizeof(Constants) == 608);
static_assert(offsetof(Constants, benders) == 96);

inline constexpr char previousText[] = R"(
cbuffer PreviousWind : register(b2)
{
    row_major float4x4 oldVp;
    float4 oldWind;
    float4 oldAnim;
    float4 oldBenders[32];
};
)";

inline constexpr char stageText[] = R"(
struct MotionStage
{
    float4 position : SV_Position;
    float4 curClip : TEXCOORD0;
    float4 prevClip : TEXCOORD1;
};
)";

inline constexpr std::string_view between(std::string_view text, std::string_view begin, std::string_view end) noexcept
{
    const auto from = text.find(begin);
    const auto to = from == std::string_view::npos ? from : text.find(end, from);
    return to == std::string_view::npos ? std::string_view{} : text.substr(from, to - from);
}

inline constexpr auto grassWind = between(level_meadow_shader::source, "float2 MeadowWindDirection()", "struct GrassVertex");
inline constexpr auto grassVertex = between(level_meadow_shader::source, "GrassStage VSGrass(", "struct GrassPixel");
inline constexpr auto treeWind = between(level_shadow_tree::source, "float2 WindDirection()", "Texture2D albedoMap");
inline constexpr auto treeVertex = between(level_surface::source, "VSOutput VSTree(", "#ifdef LEVEL_SURFACE_DEFERRED\n// Sourced hemisphere");
// The pixel shader of the other moving objects, so far plane and zero w agree.
inline constexpr auto motionPixel = between(level_object_velocity::sourceBody, "float2 PSMain(", "\n}\n");
static_assert(!grassWind.empty() && !grassVertex.empty() && !treeWind.empty() && !treeVertex.empty() && !motionPixel.empty());

inline void appendStage(std::string& text, std::string_view vertex)
{
    text.append(stageText);
    text.append(vertex);
    text.append("#define VSOutput MotionStage\n#define PSMain PSMotion\n");
    text.append(motionPixel);
    text.append("\n}\n");
}

// Entries VSMotion and PSMotion. b0 is level_meadow_shader::Constants, t2 the wind map.
inline std::string grassSource()
{
    std::string text(level_gbuffer::source);
    text.append("\n");
    text.append(level_meadow_shader::source);
    text.append(previousText);
    text.append("#define vp oldVp\n#define wind oldWind\n#define anim oldAnim\n#define benders oldBenders\n"
                "#define MeadowWindDirection OldWindDirection\n#define MeadowWindSpeed OldWindSpeed\n"
                "#define VSGrass VSGrassOld\n");
    text.append(grassWind);
    text.append(grassVertex);
    text.append("#undef vp\n#undef wind\n#undef anim\n#undef benders\n#undef VSGrass\n");
    appendStage(text, R"(
MotionStage VSMotion(GrassVertex input)
{
    MotionStage output;
    output.position = VSGrass(input).hpos;
    output.curClip = output.position;
    output.prevClip = VSGrassOld(input).hpos;
    return output;
}
)");
    return text;
}

// Entries VSMotion and PSMotion, compiled with LEVEL_SURFACE_DEFERRED and one
// LEVEL_SURFACE_PIP_WIND_ variant. b0 starts with the view projection, b1 is
// level_shadow_tree::WindConstants, t12 the wind map.
inline std::string treeSource()
{
    namespace wind = level_surface::pip_wind_shader;
    std::string text(level_gbuffer::source);
    text.append(wind::constants);
    text.append(wind::resources);
    text.append(wind::math);
    text.append(level_surface::source);
    text.append(previousText);
    text.append("#define vp oldVp\n#define windAngleVel oldWind\n#define windAnim oldAnim\n"
                "#define WindDirection OldWindDirection\n#define WindSpeed OldWindSpeed\n"
                "#define TreeTrunk OldTreeTrunk\n#define TreeBranches OldTreeBranches\n#define VSTree VSTreeOld\n");
    text.append(treeWind);
    text.append(wind::math);
    text.append(treeVertex);
    text.append("#undef vp\n#undef VSTree\n");
    appendStage(text, R"(
MotionStage VSMotion(VSTreeInput input)
{
    MotionStage output;
    output.position = VSTree(input).position;
    output.curClip = output.position;
    output.prevClip = VSTreeOld(input).position;
    return output;
}
)");
    return text;
}

} // namespace level_wind_motion
