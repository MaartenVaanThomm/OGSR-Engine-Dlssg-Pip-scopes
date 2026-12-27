#pragma once

// The pre-bloom display image of a pure-glass lens pixel. The grade and the
// bloom source map both build it from here, so they cannot drift apart.
// Added by Claude Sonnet 5.6 (lead item 104).
namespace level_lens_display_shader
{
inline constexpr char source[] = R"(
float r5LensMapChannel(float v)
{
    if (!(v > 0.0f))
        return 0.0f;
    v = min(v / (1.0f + v), 1.0f);
    return v <= 0.0031308f ? 12.92f * v
        : 1.055f * pow(saturate(v), 1.0f / 2.4f) - 0.055f;
}
float3 r5LensPlain(float3 back, float exposure)
{
    const float3 x = back * exposure;
    return float3(r5LensMapChannel(x.r), r5LensMapChannel(x.g), r5LensMapChannel(x.b));
}
// R4 reticle RGB response, using the exposure applied by the grade draw.
float3 r5LensOverlayResponse(float3 rgb, float exposure)
{
    const float3 x = rgb * exposure;
    return x * (1.0f + x / (1.7f * 1.7f)) / (1.0f + x);
}
float3 r5LensOverlays(float3 mapped, float4 scope1, float4 scope2, float exposure)
{
    mapped = lerp(mapped, r5LensOverlayResponse(scope1.rgb, exposure), scope1.a);
    return lerp(mapped, r5LensOverlayResponse(scope2.rgb, exposure), scope2.a);
}
)";
} // namespace level_lens_display_shader
