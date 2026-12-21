#pragma once

// level_pip_shader.h — native scope/PiP spatial resolve pass shader
// (N8 M1 1F-GPU). One constexpr HLSL source string only, no includes.
//
// Implements the spatial half of level_pip.h on the GPU: a fullscreen
// triangle (SV_VertexID, no input layout) samples the PiP colour (t0)
// with a linear clamp sampler (s0). Every destination pixel maps into
// the source rect exactly as level_pip::resolve: source position =
// rect origin + (dst pixel + 0.5) * rect size / dst size, sampled at
// mip 0. The clamp sampler reads the rect edge outside it, never pixels
// beyond it, matching sampleBilinear's clamped bounds. There is no
// history input and no blending: PiP never runs main temporal AA.
// Equal sizes use a resource copy instead (level_pip::chooseMode).
//
// b0 root constants (8 words): { float2 invDstSize; float4 rectUv;
// float2 pad; } where rectUv is the source rect in normalized source
// coordinates (origin xy, size zw). The native bridge carries no
// scissor rect yet, so the producer passes the full source rect.
// Author: Muse Wonder (muse-wonder-1.0, T3 Code)

namespace level_pip_shader
{

inline constexpr char source[] = R"(
cbuffer PipConstants : register(b0)
{
    float2 invDstSize;
    float4 rectUv;
    float2 pad;
};

Texture2D<float4> t_pip : register(t0);
SamplerState s_linearClamp : register(s0);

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
    float2 dstPixel = input.position.xy - 0.5f;
    float2 uv = rectUv.xy + (dstPixel + 0.5f) * invDstSize * rectUv.zw;
    return t_pip.SampleLevel(s_linearClamp, uv, 0.0f);
}
)";

} // namespace level_pip_shader
