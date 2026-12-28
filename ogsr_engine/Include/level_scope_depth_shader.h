#pragma once

#include <cstdint>

namespace level_scope_depth_shader
{
// Shared by the shader and the CPU truth-table test. The high bits cover
// both hands (0xE...) and equipment (0xF...), as in level_velocity_shader.
#define LEVEL_SCOPE_DEPTH_SKIP_HUD ((flags & 2u) != 0 && (id & 0xE0000000u) == 0xE0000000u)
#define LEVEL_SCOPE_DEPTH_STRING_IMPL(expr) #expr
#define LEVEL_SCOPE_DEPTH_STRING(expr) LEVEL_SCOPE_DEPTH_STRING_IMPL(expr)
inline constexpr bool skipHudRestore(std::uint32_t flags, std::uint32_t id)
{
    return LEVEL_SCOPE_DEPTH_SKIP_HUD;
}

inline constexpr char source[] = R"hlsl(
Texture2D<float> worldDepth : register(t0);
Texture2D<uint> hudIds : register(t1);

struct Vertex
{
    float4 clip : POSITION;
    float2 uv : TEXCOORD0;
    uint flags : TEXCOORD1;
};

struct Raster
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation uint flags : TEXCOORD1;
};

Raster VSMain(Vertex input)
{
    Raster output;
    output.position = input.clip;
    output.uv = input.uv;
    output.flags = input.flags;
    return output;
}

void PSPrime(Raster input)
{
    if ((input.flags & 1u) != 0 && length(input.uv - 0.5f) > 0.48f)
        discard;
}

float PSMain(Raster input) : SV_Depth
{
    PSPrime(input);
    return worldDepth.Load(int3(int2(input.position.xy), 0));
}

float PSRestoreHud(Raster input) : SV_Depth
{
    PSPrime(input);
    const int3 pixel = int3(int2(input.position.xy), 0);
    const uint flags = input.flags;
    const uint id = hudIds.Load(pixel);
    if ()hlsl" LEVEL_SCOPE_DEPTH_STRING(LEVEL_SCOPE_DEPTH_SKIP_HUD) R"hlsl()
        discard;
    return worldDepth.Load(pixel);
}
)hlsl";
#undef LEVEL_SCOPE_DEPTH_STRING
#undef LEVEL_SCOPE_DEPTH_STRING_IMPL
#undef LEVEL_SCOPE_DEPTH_SKIP_HUD
} // namespace level_scope_depth_shader
