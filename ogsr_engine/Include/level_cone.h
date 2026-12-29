#pragma once

// Light cones of shadowed lamps (r2_volumetric_lights), portable half: what the producer passes for one
// cone, R4's volume meshes, the constants of one draw and the shader.
//
// R4's sources: CRenderTarget::accum_volumetric (r4_rendertarget_accum_spot.cpp), combine_peak.vs/.ps,
// du_cone.cpp and du_sphere_part.cpp. The march runs in view space instead of world space: the eye is the
// origin, the light rows and the shadow receivers are view-space already, and a rigid transform changes
// neither the lengths nor the angles the shader reads.
//
// Standard C++ only. Author: Claude Opus 5.6 (T3 Code).

#include <cmath>
#include <cstdint>
#include <cstring>

#include "level_lighting.h"

namespace level_cone {

struct Cone {
    bool active = false;
    float wvp[16]{};          // volume mesh to clip space, row vectors, without the TAA offset (as R4)
    float color[3]{};         // light colour times volumetric intensity; R4 leaves the distance LOD out
    float invDistance2 = 0.f; // 1 / (volumetric distance * range)^2
};

// R4 draws nothing visible for a zero distance or intensity; bad numbers must not reach the target.
inline bool usable(const Cone& cone) noexcept {
    for (const float f : cone.wvp)
        if (!std::isfinite(f))
            return false;
    for (const float f : cone.color)
        if (!std::isfinite(f) || f < 0.f)
            return false;
    return std::isfinite(cone.invDistance2) && cone.invDistance2 > 0.f;
}

// Constants of one draw, matching cbuffer Cone below.
struct Constants {
    float wvp[16];
    float shadow[16]; // view space to the light's own tile, [0,1]
    float position[3];
    float invDistance2;
    float direction[3];
    float minusCosHalf;
    float color[3];
    uint32_t slice;    // slice of the shadow array that holds this light in the current batch
    float viewTan[2];  // tangents of half the view's horizontal and vertical angle
    float tileScale;   // tile edge / array edge
    float pad;
};
static_assert(sizeof(Constants) == 192, "one cone draw is 192 bytes");
inline constexpr uint32_t kConstantsStride = 256; // constant buffer alignment

inline Constants constants(const Cone& cone, const float shadow[16], const level_lighting::Light& light,
                           uint32_t slice, uint32_t edge, uint32_t arrayEdge, const float viewTan[2]) noexcept {
    Constants c{};
    std::memcpy(c.wvp, cone.wvp, sizeof(c.wvp));
    std::memcpy(c.shadow, shadow, sizeof(c.shadow));
    std::memcpy(c.position, light.position, sizeof(c.position));
    c.invDistance2 = cone.invDistance2;
    std::memcpy(c.direction, light.direction, sizeof(c.direction));
    c.minusCosHalf = -light.cosHalf;
    std::memcpy(c.color, cone.color, sizeof(c.color));
    c.slice = slice;
    std::memcpy(c.viewTan, viewTan, sizeof(c.viewTan));
    c.tileScale = static_cast<float>(edge) / static_cast<float>(arrayEdge);
    return c;
}

// combine_peak.vs/.ps. R4 rebuilds the view position from the screen texel and pos_decompression_params;
// clip.xy/clip.w times viewTan is the same value. The position plane keeps R4's view depth in z, 0 on sky.
inline constexpr char source[] = R"(
cbuffer Cone : register(b0)
{
    row_major float4x4 wvp;
    row_major float4x4 shadow;
    float3 lightPosition;
    float invDistance2;
    float3 lightDirection;
    float minusCosHalf;
    float3 color;
    uint slice;
    float2 viewTan;
    float tileScale;
    float pad;
};
Texture2D<float4> gPosition : register(t0);
Texture2DArray<float> gShadow : register(t1);
SamplerComparisonState gCompare : register(s0);

struct Vertex
{
    float4 hpos : SV_Position;
    float4 clip : TEXCOORD0;
};

Vertex VSMain(float3 position : POSITION)
{
    Vertex o;
    o.hpos = mul(float4(position, 1.0f), wvp);
    o.clip = o.hpos;
    return o;
}

float4 PSMain(Vertex i) : SV_Target
{
    uint2 r = uint2(i.hpos.xy);
    uint m = (r.x ^ r.y) << 1u;
    float start = float((((m & 4u) | (r.y & 2u)) >> 1u) | (((m & 2u) | (r.y & 1u)) << 2u)) * 0.0625f;
    float depth = gPosition.Load(int3(r, 0)).z;
    depth = depth < 1e-4f ? 10000.0f : depth;
    depth = min(depth, i.hpos.w);
    float3 end = float3(i.clip.xy / i.clip.w * viewTan * depth, depth);
    const uint steps = 8;
    float3 stride = normalize(end) * (length(end) / steps);
    float3 at = stride * start;
    float light = 0.0f;
    [loop] for (uint n = 0; n < steps; ++n)
    {
        float4 tile = mul(float4(at, 1.0f), shadow);
        tile /= tile.w;
        float lit = gShadow.SampleCmpLevelZero(gCompare, float3(tile.xy * tileScale, float(slice)), tile.z + 2e-4f);
        float3 toLight = lightPosition - at;
        float squared = dot(toLight, toLight);
        float strength = saturate(1.0f - squared * invDistance2);
        strength *= saturate(dot(-lightDirection, toLight * rsqrt(squared)) + minusCosHalf);
        light += lit * strength;
        at += stride;
    }
    light *= length(stride);
    light = 1.0f - exp(-light / 8);
    return float4(light * color, 0.0f);
}
)";

// du_cone.cpp (spot) and du_sphere_part.cpp (one face of a six-face lamp), value for value; the unit test
// compares them with R4's files.
inline constexpr float kSpotVertices[54] = {
    0.0000f, 0.0000f, 0.0000f, 0.5000f, 0.0000f, 1.0000f, 0.4619f, 0.1913f, 1.0000f, 0.3536f, 0.3536f, 1.0000f,
    0.1913f, 0.4619f, 1.0000f, -0.0000f, 0.5000f, 1.0000f, -0.1913f, 0.4619f, 1.0000f, -0.3536f, 0.3536f,
    1.0000f, -0.4619f, 0.1913f, 1.0000f, -0.5000f, -0.0000f, 1.0000f, -0.4619f, -0.1913f, 1.0000f, -0.3536f,
    -0.3536f, 1.0000f, -0.1913f, -0.4619f, 1.0000f, 0.0000f, -0.5000f, 1.0000f, 0.1913f, -0.4619f, 1.0000f,
    0.3536f, -0.3536f, 1.0000f, 0.4619f, -0.1913f, 1.0000f, 0.0000f, 0.0000f, 1.0000f,
};
inline constexpr uint16_t kSpotIndices[96] = {
    0, 2, 1, 0, 3, 2, 0, 4, 3, 0, 5, 4, 0, 6, 5, 0, 7, 6, 0, 8, 7, 0, 9, 8, 0, 10, 9, 0, 11, 10, 0, 12, 11, 0,
    13, 12, 0, 14, 13, 0, 15, 14, 0, 16, 15, 0, 1, 16, 17, 1, 2, 17, 2, 3, 17, 3, 4, 17, 4, 5, 17, 5, 6, 17, 6,
    7, 17, 7, 8, 17, 8, 9, 17, 9, 10, 17, 10, 11, 17, 11, 12, 17, 12, 13, 17, 13, 14, 17, 14, 15, 17, 15, 16,
    17, 16, 1,
};
inline constexpr float kFaceVertices[246] = {
    -.288675f, -.288675f, .288675f, .288675f, -.288675f, .288675f, -.288675f, .288675f, .288675f, .288675f,
    .288675f, .288675f, .000000f, .000000f, .500000f, .000000f, -.353553f, .353553f, .353553f, .000000f,
    .353553f, .000000f, .353553f, .353553f, -.353553f, .000000f, .353553f, -.204124f, -.204124f, .408248f,
    .204124f, -.204124f, .408248f, .204124f, .204124f, .408248f, -.204124f, .204124f, .408248f, -.166667f,
    -.333333f, .333333f, .000000f, -.223607f, .447214f, -.223607f, .000000f, .447214f, -.333333f, -.166667f,
    .333333f, .333333f, -.166667f, .333333f, .223607f, .000000f, .447214f, .166667f, -.333333f, .333333f,
    .166667f, .333333f, .333333f, .000000f, .223607f, .447214f, .333333f, .166667f, .333333f, -.333333f,
    .166667f, .333333f, -.166667f, .333333f, .333333f, -.257248f, -.257248f, .342997f, -.098058f, -.294174f,
    .392232f, -.117851f, -.117851f, .471405f, -.294174f, -.098058f, .392232f, .257248f, -.257248f, .342997f,
    .294174f, -.098058f, .392232f, .117851f, -.117851f, .471405f, .098058f, -.294174f, .392232f, .257248f,
    .257248f, .342997f, .098058f, .294174f, .392232f, .117851f, .117851f, .471405f, .294174f, .098058f,
    .392232f, -.257248f, .257248f, .342997f, -.294174f, .098058f, .392232f, -.117851f, .117851f, .471405f,
    -.098058f, .294174f, .392232f, -.234261f, -.312348f, .312348f, -.185695f, -.278543f, .371391f, -.278543f,
    -.185695f, .371391f, -.312348f, -.234261f, .312348f, .000000f, -.300000f, .400000f, -.109109f, -.218218f,
    .436436f, -.087039f, -.348155f, .348155f, -.121268f, .000000f, .485071f, -.218218f, -.109109f, .436436f,
    .000000f, -.121268f, .485071f, -.348155f, -.087039f, .348155f, -.300000f, .000000f, .400000f, .312348f,
    -.234261f, .312348f, .278543f, -.185695f, .371391f, .185695f, -.278543f, .371391f, .234261f, -.312348f,
    .312348f, .300000f, .000000f, .400000f, .218218f, -.109109f, .436436f, .348155f, -.087039f, .348155f,
    .109109f, -.218218f, .436436f, .121268f, .000000f, .485071f, .087039f, -.348155f, .348155f, .234261f,
    .312348f, .312348f, .185695f, .278543f, .371391f, .278543f, .185695f, .371391f, .312348f, .234261f,
    .312348f, .000000f, .300000f, .400000f, .109109f, .218218f, .436436f, .087039f, .348155f, .348155f,
    .218218f, .109109f, .436436f, .000000f, .121268f, .485071f, .348155f, .087039f, .348155f, -.312348f,
    .234261f, .312348f, -.278543f, .185695f, .371391f, -.185695f, .278543f, .371391f, -.234261f, .312348f,
    .312348f, -.218218f, .109109f, .436436f, -.348155f, .087039f, .348155f, -.109109f, .218218f, .436436f,
    -.087039f, .348155f, .348155f, .000000f, .000000f, .000000f,
};
inline constexpr uint16_t kFaceIndices[480] = {
    0, 41, 25, 25, 44, 0, 13, 42, 25, 25, 41, 13, 9, 43, 25, 25, 42, 9, 16, 44, 25, 25, 43, 16, 5, 45, 26, 26,
    47, 5, 14, 46, 26, 26, 45, 14, 9, 42, 26, 26, 46, 9, 13, 47, 26, 26, 42, 13, 4, 48, 27, 27, 50, 4, 15, 49,
    27, 27, 48, 15, 9, 46, 27, 27, 49, 9, 14, 50, 27, 27, 46, 14, 8, 51, 28, 28, 52, 8, 16, 43, 28, 28, 51, 16,
    9, 49, 28, 28, 43, 9, 15, 52, 28, 28, 49, 15, 1, 53, 29, 29, 56, 1, 17, 54, 29, 29, 53, 17, 10, 55, 29, 29,
    54, 10, 19, 56, 29, 29, 55, 19, 6, 57, 30, 30, 59, 6, 18, 58, 30, 30, 57, 18, 10, 54, 30, 30, 58, 10, 17,
    59, 30, 30, 54, 17, 4, 50, 31, 31, 61, 4, 14, 60, 31, 31, 50, 14, 10, 58, 31, 31, 60, 10, 18, 61, 31, 31,
    58, 18, 5, 62, 32, 32, 45, 5, 19, 55, 32, 32, 62, 19, 10, 60, 32, 32, 55, 10, 14, 45, 32, 32, 60, 14, 3, 63,
    33, 33, 66, 3, 20, 64, 33, 33, 63, 20, 11, 65, 33, 33, 64, 11, 22, 66, 33, 33, 65, 22, 7, 67, 34, 34, 69, 7,
    21, 68, 34, 34, 67, 21, 11, 64, 34, 34, 68, 11, 20, 69, 34, 34, 64, 20, 4, 61, 35, 35, 71, 4, 18, 70, 35,
    35, 61, 18, 11, 68, 35, 35, 70, 11, 21, 71, 35, 35, 68, 21, 6, 72, 36, 36, 57, 6, 22, 65, 36, 36, 72, 22,
    11, 70, 36, 36, 65, 11, 18, 57, 36, 36, 70, 18, 2, 73, 37, 37, 76, 2, 23, 74, 37, 37, 73, 23, 12, 75, 37,
    37, 74, 12, 24, 76, 37, 37, 75, 24, 8, 52, 38, 38, 78, 8, 15, 77, 38, 38, 52, 15, 12, 74, 38, 38, 77, 12,
    23, 78, 38, 38, 74, 23, 4, 71, 39, 39, 48, 4, 21, 79, 39, 39, 71, 21, 12, 77, 39, 39, 79, 12, 15, 48, 39,
    39, 77, 15, 7, 80, 40, 40, 67, 7, 24, 75, 40, 40, 80, 24, 12, 79, 40, 40, 75, 12, 21, 67, 40, 40, 79, 21,
    41, 0, 81, 0, 44, 81, 13, 41, 81, 44, 16, 81, 5, 47, 81, 47, 13, 81, 51, 8, 81, 16, 51, 81, 53, 1, 81, 1,
    56, 81, 17, 53, 81, 56, 19, 81, 6, 59, 81, 59, 17, 81, 62, 5, 81, 19, 62, 81, 63, 3, 81, 3, 66, 81, 20, 63,
    81, 66, 22, 81, 7, 69, 81, 69, 20, 81, 72, 6, 81, 22, 72, 81, 73, 2, 81, 2, 76, 81, 23, 73, 81, 76, 24, 81,
    8, 78, 81, 78, 23, 81, 80, 7, 81, 24, 80, 81,
};

} // namespace level_cone
