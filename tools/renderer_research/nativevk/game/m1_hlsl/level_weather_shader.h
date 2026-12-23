#pragma once

// N7 M1 native weather shaders (Worker A).
//
// Author: Muse Spark 1.3 (T3 Code harness).
//
// Standalone HLSL + C++ mirror (C++ standard library only): no
// D3D/DXGI/Vulkan/engine types appear here. r5_native_weather.h compiles
// this source strict + O3 for all six entry points (VSSky/PSSky,
// VSCloud/PSCloud, VSFull/PSFull) and D3DReflect-validates each against
// the frozen registers.
//
// What this is: the measured sky/dome/composite pass. CPU packets come
// from the real per-view data (level_weather::Stream); no imported GPU
// pixels, no sun disc, lens flares, rain or environment lighting. No R4
// shader text is copied here.
//
// Byte order (contract correction): R4 maps the numeric D3DCOLOR word
// 0xAARRGGBB to R8G8B8A8_UNORM bytes with NO swizzle
// (ogsr_engine/Layers/xrRenderDX10/dx10BufferUtils.cpp:54), so the
// shader-visible vector of the packed sky color, dome color AND wind
// words is (low byte, byte1, byte2, high byte) / 255, i.e. the low byte
// lands in .x. The HLSL below unpacks exactly that order and applies the
// frozen .xy/.wz swizzles to that vector. Independent R4 full 7-view CPU
// cloud reconstruction with this byte order holds max error .0037; the
// conventional (high-byte-first) unpack errors .18 on 46k pixels.
//
// Measured behavior:
// - Sky VS: float4(position,1)*2000 row-vector times sky.wvp, then z=w.
//   Direction xyz feeds both cubes. PS unpacks the sky color word, lerps
//   the two mip0 linear-clamp cube samples by packed-A/255, multiplies by
//   unpacked-RGB*1.7, writes alpha 0.
// - Cloud VS: float4(p,1) times dome.wvp; dir is the unpacked wind word;
//   tc0 = p.xz*0.7 + (dir.xy*2-1)*(time/10)*0.1,
//   tc1 = p.xz*2.8 + (dir.wz*2-1)*(time/10)*0.05; color is the unpacked
//   dome color word with alpha times pow(p.y,25). PS multiplies that RGBA
//   by the sum of both aniso-wrap (max 16, bias -0.5) samples.
// - Composite PS: scratch.Load, pow(max(rgb,0),2.2), alpha 1, unbounded.
// - No TAA/jitter, no native scissor, no exposure or RGB clamp.

#include <cstddef>
#include <cstdint>

namespace level_weather {

// b0 mirror: 256 bytes. wvp is consumed by the vertex stages, color by
// the pixel stages, wind/time by the cloud stages; every stage binds the
// same whole cbuffer.
struct alignas(16) Constants {
    float wvp[16]{};
    std::uint32_t color = 0;
    std::uint32_t wind = 0;
    float time = 0.0f;
    std::uint32_t pad0 = 0;
    float tail[44]{};
};

static_assert(sizeof(Constants) == 256, "level_weather::Constants must be 256 bytes");
static_assert(alignof(Constants) == 16, "level_weather::Constants must align as 16");
static_assert(offsetof(Constants, wvp) == 0, "Constants::wvp offset");
static_assert(offsetof(Constants, color) == 64, "Constants::color offset");
static_assert(offsetof(Constants, wind) == 68, "Constants::wind offset");
static_assert(offsetof(Constants, time) == 72, "Constants::time offset");

inline constexpr char source[] = R"(
cbuffer WeatherConstants : register(b0)
{
    row_major float4x4 wvp;
    uint color;
    uint wind;
    float time;
    uint pad0;
    float4 tail[11];
};

TextureCube skyTex0 : register(t0);
TextureCube skyTex1 : register(t1);
Texture2D<float4> cloudTex0 : register(t2);
Texture2D<float4> cloudTex1 : register(t3);
Texture2D<float4> scratchTex : register(t4);
SamplerState skySamp : register(s0);
SamplerState cloudSamp : register(s1);

struct SkyVary
{
    float4 pos : SV_Position;
    float3 dir : TEXCOORD0;
};

struct CloudVary
{
    float4 pos : SV_Position;
    float4 col : TEXCOORD0;
    float2 tc0 : TEXCOORD1;
    float2 tc1 : TEXCOORD2;
};

// R4 D3DCOLOR byte order with no swizzle: .x is the LOW byte.
float4 N7Unpack(uint packed)
{
    return float4(
        float(packed & 0xFFu) / 255.0f,
        float((packed >> 8) & 0xFFu) / 255.0f,
        float((packed >> 16) & 0xFFu) / 255.0f,
        float((packed >> 24) & 0xFFu) / 255.0f);
}

SkyVary VSSky(float3 pos : POSITION, float3 dir : TEXCOORD0)
{
    SkyVary output;
    float4 wp = mul(float4(pos, 1.0f) * 2000.0f, wvp);
    wp.z = wp.w;
    output.pos = wp;
    output.dir = dir;
    return output;
}

float4 PSSky(SkyVary v) : SV_Target0
{
    float4 s0 = skyTex0.SampleLevel(skySamp, v.dir, 0);
    float4 s1 = skyTex1.SampleLevel(skySamp, v.dir, 0);
    float4 tint = N7Unpack(color);
    float3 mixed = lerp(s0.rgb, s1.rgb, tint.a);
    return float4(mixed * (tint.rgb * 1.7f), 0.0f);
}

CloudVary VSCloud(float3 pos : POSITION, float3 dir : TEXCOORD0)
{
    CloudVary output;
    output.pos = mul(float4(pos, 1.0f), wvp);
    float4 w = N7Unpack(wind);
    output.tc0 = pos.xz * 0.7f + (w.xy * 2.0f - 1.0f) * (time / 10.0f) * 0.1f;
    output.tc1 = pos.xz * 2.8f + (w.wz * 2.0f - 1.0f) * (time / 10.0f) * 0.05f;
    float4 c = N7Unpack(color);
    c.a *= pow(pos.y, 25.0f);
    output.col = c;
    return output;
}

float4 PSCloud(CloudVary v) : SV_Target0
{
    float4 s = cloudTex0.Sample(cloudSamp, v.tc0) + cloudTex1.Sample(cloudSamp, v.tc1);
    return v.col * s;
}

float4 VSFull(uint vertexId : SV_VertexID) : SV_Position
{
    float2 uv = float2((vertexId << 1) & 2, vertexId & 2);
    return float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 0.0f, 1.0f);
}

float4 PSFull(float4 svPos : SV_Position) : SV_Target0
{
    int2 px = int2(svPos.xy);
    float3 c = scratchTex.Load(int3(px, 0)).rgb;
    return float4(pow(max(c, 0.0f), 2.2f), 1.0f);
}
)";

} // namespace level_weather
