#pragma once

// level_ui_shader.h — shared native UI flat display pass shader (N6 M4, A).
//
// Standalone header-only unit. No PCH, no engine, Windows, D3D or C++
// standard library includes: one constexpr HLSL source string only.
// Both the D3D12 native pass (r5_native_ui.h, A) and the D3D11 reference
// (xrRenderPC_R4/r4_ui.h, C) compile this same source, so the two APIs run
// pixel-identical math on the same adapter.
//
// Frozen contract (n6-m4): VSMain/PSMain, strict O3, shader model 5.0. IA
// POSITION0 float2 @0, COLOR0 R8G8B8A8_UNORM @8, TEXCOORD0 float2 @12.
// b0 { float2 invSize; uint role; uint pad; } (16 bytes, both stages),
// PS Texture2D t0 and sampler s0 (linear clamp, mip 0). VS maps
// xy = ((P + 0.5) * invSize * 2 - 1) * float2(1, -1) with z = .0001 and
// w = .9999 (matching FVF::TL::set defaults) and swizzles color.bgra, per
// the repo stub_notransform_t.vs. PS roles (level_ui::Role values):
// Artwork (1) sample * color, Glyph (2) float4(color.rgb, tex.a * color.a),
// Inverse (3) float4(tex.rgb, 1 - tex.a) ignoring vertex colour per repo
// font2.ps, Reticle (4) vertex color (callers bind a white dummy),
// Movie (5) exact repo yuv2rgb.ps ignoring sampled alpha, vertex alpha,
// TintedGlyph (6) exactly Artwork: tex * tint, no gamma (stock stub_default
// pixel shader used by actual font batches).
// No exposure or transfer, no multiplying RGB by alpha in the shader.
// Both APIs draw in order over the full display viewport: no depth, no
// cull, scissor per draw, RGBA8 UNORM RT, RGB straight
// SRC_ALPHA/INV_SRC_ALPHA ADD, alpha ONE/INV_SRC_ALPHA ADD.
// No baked-in frame IDs or fixture assumptions.
// Author: Muse Spark 1.3 (Meta, T3 Code)

namespace level_ui
{

inline constexpr char source[] = R"(
cbuffer UiConstants : register(b0)
{
    float2 invSize;
    uint role;
    uint pad;
};

struct VSInput
{
    float2 position : POSITION0;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
};

struct VSOutput
{
    float4 position : SV_Position;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
};

VSOutput VSMain(VSInput input)
{
    VSOutput output;
    float2 xy = (input.position + 0.5f) * invSize * 2.0f - 1.0f;
    output.position = float4(xy.x, -xy.y, 0.0001f, 0.9999f);
    output.color = input.color.bgra;
    output.uv = input.uv;
    return output;
}

Texture2D t0 : register(t0);
SamplerState s0 : register(s0);

float4 PSMain(VSOutput input) : SV_Target0
{
    float4 tex = t0.Sample(s0, input.uv);
    if (role == 1u)
    {
        return tex * input.color;
    }
    if (role == 2u)
    {
        return float4(input.color.rgb, tex.a * input.color.a);
    }
    if (role == 3u)
    {
        return float4(tex.rgb, 1.0f - tex.a);
    }
    if (role == 4u)
    {
        return input.color;
    }
    if (role == 5u)
    {
        float y = tex.z;
        float u = tex.y;
        float v = tex.x;
        float c = 1.16406f;
        float3 rgb = float3(c, c, c) * y
            + float3(0.0f, -0.390625f, 2.01562f) * u
            + float3(1.59765f, -0.8125f, 0.0f) * v
            + float3(-0.86961f, 0.53076f, -1.0786f);
        return float4(rgb, input.color.a);
    }
    if (role == 6u)
    {
        return tex * input.color;
    }
    return float4(0.0f, 0.0f, 0.0f, 0.0f);
}
)";

} // namespace level_ui
