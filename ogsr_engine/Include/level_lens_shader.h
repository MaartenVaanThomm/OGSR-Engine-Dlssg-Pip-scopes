#pragma once

// level_lens_shader.h — native lens composite pass shader (N8 M1 1G-GPU).
// One constexpr HLSL source string only, no includes.
//
// Implements level_lens::composite on the GPU: a fullscreen triangle
// (SV_VertexID, no input layout, no depth) loads the main colour (t0)
// and the scope colour (t1, part 5's display-sized scope target) at the
// same pixel, computes the aspect-corrected circle mask exactly as
// level_lens::maskAt, and writes lens*m + (scene*eyecupShade)*(1-m).
// Both inputs are display-referred (the measured R4 placement: the
// scope picture is tonemapped once in its own combine and the lens
// composites it over the tonemapped main image). No tone curve is
// applied to either input here — a second curve on the lens alone is
// the double-tonemap failure and stays detectable by construction.
//
// b0 root constants (8 words): { float centerX; float centerY;
// float radius; float feather; float aspect; float eyecupShade;
// float invWidth; float invHeight; }. The circle is recomputed per
// frame on the CPU (level_lens::updateCircle); the bridge carries no
// aim/zoom state yet, so the producer passes the contract defaults
// (centred, radius 0.25, eyecupShade 1 = surround unchanged).
// Author: Muse Wonder (muse-wonder-1.0, T3 Code)

namespace level_lens_shader
{

inline constexpr char source[] = R"(
cbuffer LensConstants : register(b0)
{
    float centerX;
    float centerY;
    float radius;
    float feather;
    float aspect;
    float eyecupShade;
    float invWidth;
    float invHeight;
};

Texture2D<float4> t_scene : register(t0);
Texture2D<float4> t_lens : register(t1);

struct VSOutput
{
    float4 position : SV_Position;
};

VSOutput VSMain(uint vertexId : SV_VertexID)
{
    VSOutput output;
    float x = vertexId == 1u ? 3.0f : -1.0f;
    float y = vertexId == 2u ? 3.0f : -1.0f;
    output.position = float4(x, y, 0.0f, 1.0f);
    return output;
}

float4 PSMain(VSOutput input) : SV_Target0
{
    int2 pixel = int2(input.position.xy);
    float4 scene = t_scene.Load(int3(pixel, 0));
    float4 lens = t_lens.Load(int3(pixel, 0));
    float nx = ((pixel.x + 0.5f) * invWidth - centerX) * aspect + centerX;
    float ny = (pixel.y + 0.5f) * invHeight;
    float d = length(float2(nx - centerX, ny - centerY));
    float m;
    if (feather <= 0.0f)
        m = d <= radius ? 1.0f : 0.0f;
    else
        m = saturate((radius - d) / feather + 0.5f);
    float3 outRgb = lens.rgb * m + (scene.rgb * eyecupShade) * (1.0f - m);
    return float4(outRgb, scene.a);
}
)";

} // namespace level_lens_shader
