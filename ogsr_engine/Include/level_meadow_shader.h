#pragma once

// N7 meadow grass/LOD deferred G-buffer HLSL for the native D3D12 level path.
//
// Standalone: C++ standard headers only, no engine or graphics includes.
// The text is the single source the r5 native meadow pipeline compiles four
// times (entries VSGrass/PSGrass/VSLod/PSLod, SM 5.0, strict + O3, warnings
// as errors); compile ONLY as level_gbuffer::source + "\n" + this source so
// PackPosition is visible. No external shader is loaded. Original wording;
// the math mirrors the measured R4 deffer_grass and lod pairs with no
// history and no TAA jitter:
//
// Vectors stay row vectors (mul(v, M)): the recorder memcpys
// viewProjection, view and projection, so the shader post-multiplies. The
// per-instance 3x4 frame keeps its own mul order.
//
// * Grass vertex: world position from the three instance rows, height above
//   the instance base, terrain-slope shift scaled by the align word, wind
//   from the direction/velocity/minimum-speed words with the flow map at
//   mip 0, and current-frame benders with a guarded normalize. Normals go
//   through the view rotation only (the recorder holds world as identity).
// * Grass pixel: base-sample alpha test against params.x, then the Bayer
//   test on the instance alpha with the index projected from the
//   projection matrix and screen extent; material 0.15 with the supplied
//   gloss.
// * LOD vertex: linear blend of the two ends, normals, uvs and packed
//   words by the packed factor; hemi scale times 3.1.
// * LOD pixel: linear blend of both base and hemi samples (normals
//   expanded from the hemi rgb), fixed 96/255 clip, gloss 2/255,
//   material 0.
// * Both pixels push the view depth out by normal.z * 0.025 and write the
//   three native deferred targets (draw id, albedo/gloss, PackPosition).
//
// Author -- Muse Spark 1.3 (T3 Code harness).

#include <cstddef>
#include <cstdint>

namespace level_meadow_shader
{

// Root b0 mirror, 800 bytes in order: view-projection triple, grass wind
// setup, bender setup, (alphaRef, gloss, align, unused), wind
// (direction angle, velocity, tree minimum speed, unused), flow clock,
// screen extent, then the 32 current-frame benders.
struct Constants
{
    float vp[16]{};
    float view[16]{};
    float projection[16]{};
    float grass[4]{};
    float setup[4]{};
    float params[4]{};
    float wind[4]{};
    float anim[4]{};
    float screen[4]{};
    float benders[32][4]{};
};
static_assert(sizeof(Constants) == 800, "level_meadow_shader::Constants must be 800 bytes");
static_assert(offsetof(Constants, vp) == 0, "vp must start at 0");
static_assert(offsetof(Constants, view) == 64, "view must start at 64");
static_assert(offsetof(Constants, projection) == 128, "projection must start at 128");
static_assert(offsetof(Constants, grass) == 192, "grass must start at 192");
static_assert(offsetof(Constants, setup) == 208, "setup must start at 208");
static_assert(offsetof(Constants, params) == 224, "params must start at 224");
static_assert(offsetof(Constants, wind) == 240, "wind must start at 240");
static_assert(offsetof(Constants, anim) == 256, "anim must start at 256");
static_assert(offsetof(Constants, screen) == 272, "screen must start at 272");
static_assert(offsetof(Constants, benders) == 288, "benders must start at 288");

inline constexpr char vsGrassEntry[] = "VSGrass";
inline constexpr char psGrassEntry[] = "PSGrass";
inline constexpr char vsLodEntry[] = "VSLod";
inline constexpr char psLodEntry[] = "PSLod";
inline constexpr char vsProfile[] = "vs_5_0";
inline constexpr char psProfile[] = "ps_5_0";

inline constexpr char constantsName[] = "MeadowConstants";
inline constexpr char drawName[] = "DrawId";
inline constexpr char baseName[] = "baseMap";
inline constexpr char hemiName[] = "hemiMap";
inline constexpr char wavesName[] = "windWaves";
inline constexpr char samplerName[] = "levelSampler";
inline constexpr char linearName[] = "linearWrap";

inline constexpr char source[] = R"(
cbuffer MeadowConstants : register(b0)
{
    row_major float4x4 vp;
    row_major float4x4 view;
    row_major float4x4 projection;
    float4 grass;
    float4 setup;
    float4 params;
    float4 wind;
    float4 anim;
    float4 screen;
    float4 benders[32];
};

cbuffer DrawId : register(b1)
{
    uint drawId;
};

Texture2D baseMap : register(t0);
Texture2D hemiMap : register(t1);
Texture2D windWaves : register(t2);
SamplerState levelSampler : register(s0);
SamplerState linearWrap : register(s1);

// Wind words in, direction and clamped speed out: angle offset then the max
// of the configured tree minimum and the saturated velocity.
float2 MeadowWindDirection()
{
    float radians = -wind.x + 1.57079f;
    return float2(cos(radians), sin(radians));
}

float MeadowWindSpeed()
{
    return max(wind.z, saturate(wind.y * 0.001f));
}

struct GrassVertex
{
    float3 position : POSITION0;
    float3 misc : TEXCOORD0;
    float4 row0 : TEXCOORD1;
    float4 row1 : TEXCOORD2;
    float4 row2 : TEXCOORD3;
    float4 constants : TEXCOORD4;
    float4 ground : TEXCOORD5;
};

struct GrassStage
{
    float4 hpos : SV_Position;
    float2 uv : TEXCOORD0;
    float3 viewPos : TEXCOORD1;
    float3 viewNormal : TEXCOORD2;
    float hemi : TEXCOORD3;
    float alpha : TEXCOORD4;
};

GrassStage VSGrass(GrassVertex input)
{
    float3x4 frame = float3x4(input.row0, input.row1, input.row2);
    float hemi = input.constants.x;
    float alpha = input.constants.y;
    bool animate = input.constants.z == 0.0f;
    float3 ground = input.ground.xyz;

    float3 world = mul(frame, float4(input.position, 1.0f));
    float height = world.y - frame._24;

    world.xz -= 0.5f * ground.xz * height * params.z;

    if (animate)
    {
        float limit = saturate(height * height - 0.01f) * saturate(1.0f - height * 0.1f);
        float2 offset = -anim.xy * grass.x;
        float4 flow = windWaves.SampleLevel(linearWrap, (world.xz + offset) * 0.018f, 0.0f);
        float2 sway = (flow.xy * 2.0f - 1.0f) * grass.y;
        float2 push = flow.z * MeadowWindDirection() * grass.z;
        float3 gust = float3(sway.x + push.x, flow.z * grass.w, sway.y + push.y) *
            MeadowWindSpeed() * limit;
        world += gust;

        for (uint b = 0u; b < (uint)setup.w; ++b)
        {
            float3 anchor = benders[b].xyz;
            float3 facing = benders[b + 16u].xyz;
            float radius = benders[b].w;
            float2 strength = benders[b + 16u].ww;
            bool anchored = radius <= 0.0f;
            float bound = 1.0f - saturate(abs(world.y - anchor.y) / (anchored ? 2.0f : radius));
            bound *= height;
            float reach = anchored ? setup.x : radius;
            float2 give = anchored ? strength * setup.yz : strength;
            float range = distance(world.xz, anchor.xz);
            float bend = 1.0f - saturate(range / (reach + 0.001f));
            float3 delta = world - anchor;
            float extent = length(delta);
            float3 shove = extent > 0.000001f ? delta / extent * bend : float3(0.0f, 0.0f, 0.0f);
            float gate = facing.y >= -1.0f ? saturate(dot(shove, facing) * 5.0f) : 1.0f;
            shove.xz *= gate;
            world.xz += shove.xz * 2.0f * give.x * bound;
            world.y -= bend * 0.6f * give.y * bound * gate;
        }
    }

    float3 viewNormal = mul(ground, (float3x3)view);
    float3 viewPos = mul(float4(world, 1.0f), view).xyz;

    GrassStage output;
    output.hpos = mul(float4(world, 1.0f), vp);
    output.uv = input.misc.xy;
    output.viewPos = viewPos;
    output.viewNormal = viewNormal;
    output.hemi = hemi;
    output.alpha = alpha;
    return output;
}

struct GrassPixel
{
    float4 hpos : SV_Position;
    float2 uv : TEXCOORD0;
    float3 viewPos : TEXCOORD1;
    float3 viewNormal : TEXCOORD2;
    float hemi : TEXCOORD3;
    float alpha : TEXCOORD4;
};

struct MeadowGbuffer
{
    uint id : SV_Target0;
    float4 albedoGloss : SV_Target1;
    float4 positionData : SV_Target2;
};

static const float kBayer[16] = {
    1.0f / 17.0f, 9.0f / 17.0f, 3.0f / 17.0f, 11.0f / 17.0f,
    13.0f / 17.0f, 5.0f / 17.0f, 15.0f / 17.0f, 7.0f / 17.0f,
    4.0f / 17.0f, 12.0f / 17.0f, 2.0f / 17.0f, 10.0f / 17.0f,
    16.0f / 17.0f, 8.0f / 17.0f, 14.0f / 17.0f, 6.0f / 17.0f
};

MeadowGbuffer PSGrass(GrassPixel input)
{
    float4 albedo = baseMap.Sample(levelSampler, input.uv);
    clip(albedo.a - params.x);

    float4 clipPos = mul(float4(input.viewPos, 1.0f), projection);
    float2 screenUv = (clipPos.xy / clipPos.w) * float2(0.5f, -0.5f) + 0.5f;
    float2 ditherUv = screenUv * screen.xy;
    uint ditherIndex = (uint(ditherUv.x) % 4u) * 4u + uint(ditherUv.y) % 4u;
    clip(input.alpha - kBayer[ditherIndex]);

    float3 normal = normalize(input.viewNormal);
    float depth = input.viewPos.z + normal.z * 0.025f;

    MeadowGbuffer output;
    output.id = drawId;
    output.albedoGloss = float4(albedo.rgb, params.y);
    output.positionData = PackPosition(normal, depth, input.hemi, 0.15f);
    return output;
}

struct LodVertex
{
    float3 end0 : POSITION0;
    float3 end1 : POSITION1;
    float3 normal0 : NORMAL0;
    float3 normal1 : NORMAL1;
    float4 packedSun : COLOR0;
    float2 uv0 : TEXCOORD0;
    float2 uv1 : TEXCOORD1;
    float4 packedTint0 : TEXCOORD2;
    float4 packedTint1 : TEXCOORD3;
};

struct LodStage
{
    float4 hpos : SV_Position;
    float2 uv0 : TEXCOORD0;
    float2 uv1 : TEXCOORD1;
    float3 viewPos : TEXCOORD2;
    float4 blend : TEXCOORD3;
};

LodStage VSLod(LodVertex input)
{
    float factor = input.packedSun.w;
    float4 world = float4(lerp(input.end0, input.end1, factor), 1.0f);
    float hemi = lerp(input.packedTint0.w, input.packedTint1.w, factor) * 3.1f;

    LodStage output;
    output.hpos = mul(world, vp);
    output.uv0 = input.uv0;
    output.uv1 = input.uv1;
    output.viewPos = mul(world, view).xyz;
    // R8G8B8A8 holds the engine word byte-for-byte, so the low uA byte is
    // x; R4's .zyx swizzle is dropped and alpha is read from x.
    output.blend = float4(hemi, hemi, input.packedSun.x, factor);
    return output;
}

struct LodPixel
{
    float4 hpos : SV_Position;
    float2 uv0 : TEXCOORD0;
    float2 uv1 : TEXCOORD1;
    float3 viewPos : TEXCOORD2;
    float4 blend : TEXCOORD3;
};

MeadowGbuffer PSLod(LodPixel input)
{
    float4 layer0 = baseMap.Sample(levelSampler, input.uv0);
    float4 layer1 = baseMap.Sample(levelSampler, input.uv1);
    float4 sample0 = hemiMap.Sample(linearWrap, input.uv0);
    float4 sample1 = hemiMap.Sample(linearWrap, input.uv1);

    float4 albedo = lerp(layer0, layer1, input.blend.w);
    albedo.a *= input.blend.z;
    float3 bent = lerp(sample0.rgb * 2.0f - 1.0f, sample1.rgb * 2.0f - 1.0f, input.blend.w);
    float hemi = lerp(sample0.a, sample1.a, input.blend.w) * input.blend.x;

    clip(albedo.a - (96.0f / 255.0f));

    float3 normal = normalize(bent);
    float depth = input.viewPos.z + normal.z * 0.025f;

    MeadowGbuffer output;
    output.id = drawId;
    output.albedoGloss = float4(albedo.rgb, 2.0f / 255.0f);
    output.positionData = PackPosition(normal, depth, hemi, 0.0f);
    return output;
}
)";

} // namespace level_meadow_shader
