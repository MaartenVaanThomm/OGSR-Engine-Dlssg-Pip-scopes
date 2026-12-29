#pragma once

namespace level_scope_depth_shader
{
inline constexpr char source[] = R"hlsl(
Texture2D<float> worldDepth : register(t0);

struct Vertex
{
    float4 clip : POSITION;
    float2 uv : TEXCOORD0;
    uint maskUv : TEXCOORD1;
};

struct Raster
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation uint maskUv : TEXCOORD1;
};

Raster VSMain(Vertex input)
{
    Raster output;
    output.position = input.clip;
    output.uv = input.uv;
    output.maskUv = input.maskUv;
    return output;
}

void PSPrime(Raster input)
{
    if (input.maskUv != 0 && input.uv.x <= 1.5f && length(input.uv - 0.5f) > 0.48f)
        discard;
}

float PSMain(Raster input) : SV_Depth
{
    if (input.maskUv != 0 && length(input.uv - 0.5f) > 0.48f)
        discard;
    return worldDepth.Load(int3(int2(input.position.xy), 0));
}

float PSThermalRestore(Raster input) : SV_Depth
{
    PSPrime(input);
    return worldDepth.Load(int3(int2(input.position.xy), 0));
}
)hlsl";
} // namespace level_scope_depth_shader
