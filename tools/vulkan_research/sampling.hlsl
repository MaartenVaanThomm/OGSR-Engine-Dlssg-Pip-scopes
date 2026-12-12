#ifdef __spirv__
#define BIND(i) [[vk::binding(i,0)]]
#define LOC(i) [[vk::location(i)]]
#else
#define BIND(i)
#define LOC(i)
#endif

BIND(32) Texture2D baseMap : register(t0);
BIND(41) Texture2D detailMap : register(t2);
BIND(67) SamplerState baseSampler : register(s1);

struct Result {
    float4 a : SV_Target0;
    float4 b : SV_Target1;
    float2 c : SV_Target2;
    float4 d : SV_Target3;
};

float4 bytesOf(float v) {
    return (asuint(v) >> uint4(0,8,16,24)) & 255u;
}

#if MODE == 10
Result main(
#ifndef __spirv__
    // Preserve the frozen VS register packing so SV_Position arrives at v8.
    float2 uv : TEXCOORD0, float2 detail : TEXCOORD5, float4 p : TEXCOORD1,
    float3 t : TEXCOORD2, float3 b : TEXCOORD3, float3 n : TEXCOORD4,
    float4 spare : TEXCOORD7, float4 current : TEXCOORD8, float4 previous : TEXCOORD9,
#endif
    float4 position : SV_Position) {
#else
Result main(LOC(0) float2 uv : TEXCOORD0, LOC(6) float2 detail : TEXCOORD5) {
#endif
    Result o;
    o.c = 0;
    o.d = 0;
#if MODE < 3 || MODE == 6 || MODE == 7
    float2 x = detail;
#if MODE == 1
    x = ddx(detail);
#elif MODE == 2
    x = ddy(detail);
#elif MODE == 6
    x = ddx_coarse(detail);
#elif MODE == 7
    x = ddy_coarse(detail);
#endif
    // Store all 32 bits of each component, even on half/UNORM targets.
    o.a = bytesOf(x.x);
    o.b = bytesOf(x.y) / 255.0;
#elif MODE == 3
    o.a = baseMap.Sample(baseSampler, uv);
    o.b = detailMap.Sample(baseSampler, detail);
#elif MODE == 4
    o.a = baseMap.SampleLevel(baseSampler, uv, 0);
    o.b = detailMap.SampleLevel(baseSampler, detail, 0);
#elif MODE == 5
    o.a = baseMap.SampleGrad(baseSampler, uv, ddx(uv), ddy(uv));
    o.b = detailMap.SampleGrad(baseSampler, detail, ddx(detail), ddy(detail));
#elif MODE == 8
    o.a = baseMap.SampleGrad(baseSampler, uv, ddx_coarse(uv), ddy_coarse(uv));
    o.b = detailMap.SampleGrad(baseSampler, detail, ddx_coarse(detail), ddy_coarse(detail));
#elif MODE == 9
    o.a = baseMap.SampleGrad(baseSampler, uv, ddx_fine(uv), ddy_fine(uv));
    o.b = detailMap.SampleGrad(baseSampler, detail, ddx_fine(detail), ddy_fine(detail));
#elif MODE == 10
    // Exact binary fractions. Repeat the grid to span the irregular stencil mask.
    float minor = (1 + (uint(position.x) & 255)) / 32.0;
    float ratio = 1 + (uint(position.y) & 127) / 4.0;
    float major = minor * ratio;
    o.a = float4(minor, ratio, 0, 1);
    o.b = detailMap.SampleGrad(baseSampler, float2(0.5, 0.5),
                              float2(major / 2048, 0), float2(0, minor / 2048));
#endif
    return o;
}
