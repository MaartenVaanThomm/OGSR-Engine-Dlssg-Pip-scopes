#pragma once

// level_post_shader.h — native post chain pass shader (N8 M1 1H-GPU).
// One constexpr HLSL source string only, no includes.
//
// GPU form of level_post.h: one fullscreen triangle (SV_VertexID, no
// input layout, no depth) with a mode constant selecting the stage —
// 0 bright-pass (max(v-threshold, 0) per channel), 1 horizontal box
// blur, 2 vertical box blur (separable pair, edge-clamped, radius 0 is
// an exact copy), 3 bloom add (t0 + t1 * strength), 4 plain copy. The
// chain order and skip accounting live on the CPU in level_post::Chain
// (bloom, blur, SSFX bloom, DOF), exactly as the contract logs them.
// Scratch targets are FP16, so a highlight above 1.0 survives every
// stage; nothing in this shader clamps to 1.0 (the RGBA8 write at the
// end of the chain clamps by format, which is the pre-existing native
// display boundary, not a chain stage).
//
// b0 root constants (8 words): { float threshold; float strength;
// float radius; uint mode; float invWidth; float invHeight;
// float pad0; float pad1; }. t0 is the stage input, t1 the blurred
// bright-pass for the add stage. All reads are Load at mip 0.
// Author: Muse Wonder (muse-wonder-1.0, T3 Code)

namespace level_post_shader
{

inline constexpr char source[] = R"(
cbuffer PostConstants : register(b0)
{
    float threshold;
    float strength;
    float radius;
    uint mode;
    float invWidth;
    float invHeight;
    float pad0;
    float pad1;
};

Texture2D<float4> t_input : register(t0);
Texture2D<float4> t_blurred : register(t1);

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

// Rest-of-M1 trace test: synthetic FP16-range fixture (centre pixel
// 4.0, rest 0.25, the CPU fixture in tests/test_level_post.cpp) so a
// sampled run can prove a >1.0 highlight survives the GPU chain even
// though the live chain input is the RGBA8 scene colour.
float3 syntheticValue(int2 pixel, int width, int height)
{
    return (pixel.x == width / 2 && pixel.y == height / 2)
        ? float3(4.0f, 4.0f, 4.0f) : float3(0.25f, 0.25f, 0.25f);
}

float4 PSMain(VSOutput input) : SV_Target0
{
    int2 pixel = int2(input.position.xy);
    int width = (int)(1.0f / invWidth + 0.5f);
    int height = (int)(1.0f / invHeight + 0.5f);
    if (mode == 6u)
    {
        float3 s = syntheticValue(pixel, width, height);
        return float4(max(s - threshold, 0.0f), 1.0f);
    }
    if (mode == 8u)
    {
        // Deliberate clamp control: saturating the synthetic input
        // before the bright pass kills the 4.0 highlight at
        // threshold 1 (bright == 0), proving the trace detects an
        // upstream clamp.
        float3 s = syntheticValue(pixel, width, height);
        return float4(max(saturate(s) - threshold, 0.0f), 1.0f);
    }
    if (mode == 7u)
    {
        float3 base = syntheticValue(pixel, width, height);
        float4 blurred = t_blurred.Load(int3(pixel, 0));
        return float4(base + blurred.rgb * strength, 1.0f);
    }
    if (mode == 0u)
    {
        float4 c = t_input.Load(int3(pixel, 0));
        return float4(max(c.rgb - threshold, 0.0f), c.a);
    }
    if (mode == 1u || mode == 2u)
    {
        int r = (int)(radius + 0.5f);
        float3 sum = float3(0.0f, 0.0f, 0.0f);
        float alpha = 0.0f;
        for (int o = -8; o <= 8; ++o)
        {
            if (o < -r || o > r)
                continue;
            int2 p = pixel;
            if (mode == 1u)
                p.x = clamp(pixel.x + o, 0, width - 1);
            else
                p.y = clamp(pixel.y + o, 0, height - 1);
            float4 v = t_input.Load(int3(p, 0));
            sum += v.rgb;
            alpha += v.a;
        }
        float span = (float)(2 * r + 1);
        return float4(sum / span, alpha / span);
    }
    if (mode == 3u)
    {
        float4 base = t_input.Load(int3(pixel, 0));
        float4 blurred = t_blurred.Load(int3(pixel, 0));
        return float4(base.rgb + blurred.rgb * strength, base.a);
    }
    return t_input.Load(int3(pixel, 0));
}
)";

} // namespace level_post_shader
