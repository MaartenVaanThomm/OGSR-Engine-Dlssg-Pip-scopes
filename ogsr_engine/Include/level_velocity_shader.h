#pragma once

// level_velocity_shader.h — native camera velocity generation shader
// (N8 M1 1C-GPU follow-up feeding 1E). One constexpr HLSL source only.
//
// Fullscreen pass (SV_VertexID, no input layout) that fills the
// R16G16_FLOAT velocity target from the scene depth (t0): each pixel's
// clip position is unprojected through the inverse current
// view-projection, then projected through the previous
// view-projection; velocity = current NDC - previous NDC, the
// level_motion::computeVelocityNdc convention for a world-space point
// (row-major, row-vector matrices, hence row_major in the cbuffer).
// This is camera velocity for static geometry; per-object motion from
// draw.previous / previousPalette (rigid, skin, hands, equipment) is
// the remaining writer work and vegetation has no previous data in the
// contracts at all. Sky (depth at the far plane) gets zero velocity,
// and frames without a previous view-projection never run the pass,
// so velocity stays the contract's zero-motion path there. PiP never
// runs it: its velocity target stays explicitly unbound, as in R4.
//
// b0 root constants (36 words): row_major float4x4 invViewProjection,
// row_major float4x4 prevViewProjection, float invWidth, float
// invHeight, float pad0, float pad1. Author: Muse Wonder (T3 Code)

namespace level_velocity_shader
{

inline constexpr char source[] = R"(
cbuffer VelocityConstants : register(b0)
{
    row_major float4x4 invViewProjection;
    row_major float4x4 prevViewProjection;
    float invWidth;
    float invHeight;
    float pad0;
    float pad1;
};

Texture2D<float> t_depth : register(t0);
Texture2D<uint> t_id : register(t1);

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

float2 PSMain(VSOutput input) : SV_Target0
{
    int2 pixel = int2(input.position.xy);
    float depth = t_depth.Load(int3(pixel, 0));
    // HUD hands/equipment use the 0xE/0xF ID ranges and a compressed depth
    // viewport. Keep a view-locked fallback if their velocity overlay misses.
    if (depth >= 0.99999f || (t_id.Load(int3(pixel, 0)) & 0xE0000000u) == 0xE0000000u)
        return float2(0.0f, 0.0f);
    float2 ndc = float2((pixel.x + 0.5f) * invWidth * 2.0f - 1.0f,
                        1.0f - (pixel.y + 0.5f) * invHeight * 2.0f);
    float4 clip = float4(ndc, depth, 1.0f);
    float4 world4 = mul(clip, invViewProjection);
    if (abs(world4.w) < 1e-8f)
        return float2(0.0f, 0.0f);
    float4 world = float4(world4.xyz / world4.w, 1.0f);
    float4 prevClip = mul(world, prevViewProjection);
    if (abs(prevClip.w) < 1e-8f)
        return float2(0.0f, 0.0f);
    float2 prevNdc = prevClip.xy / prevClip.w;
    return ndc - prevNdc;
}
)";

} // namespace level_velocity_shader
