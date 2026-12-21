#pragma once

namespace level_post_shafts_shader
{
inline constexpr char source[] = R"hlsl(
// E0 binds Position. E1–E3 bind the previous shafts target.
Texture2D<float4> source_texture : register(t0);
Texture2D<float4> scene_texture : register(t1);
SamplerState rt_linear : register(s0);
cbuffer Shafts : register(b0)
{
    float4 input_res;
    float4 eye_position;
    float4 eye_direction;
    float4 L_sun_dir_w;
    row_major float4x4 m_VP;
    float4 ssss_params;
    float4 L_sun_color;
};

struct ScreenVertex
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

ScreenVertex VSMain(uint id : SV_VertexID)
{
    ScreenVertex result;
    result.uv = float2((id & 1) * 2, (id >> 1) * 2);
    result.position = float4(result.uv * float2(2, -2) + float2(-1, 1), 1, 1);
    return result;
}

float sceneDepth(float2 uv, float2 offset)
{
    const int2 pixel = int2((uv + offset * input_res.zw) * input_res.xy);
    const float z = source_texture.Load(int3(pixel, 0)).z;
    return saturate(z / 180.0f) * step(0.001f, z);
}

float4 PSMain(ScreenVertex input) : SV_Target
{
    const float a = sceneDepth(input.uv, float2(0, 1));
    const float b = sceneDepth(input.uv, float2(1, 0.65f));
    const float c = sceneDepth(input.uv, float2(-1, 0.65f));
    const float alpha = (a + b + c) * 0.333f;
    const float rgb = saturate(1 - alpha * 1000);
    // Preserve R4's RGBA8_UNORM store in the FP16 mask used for native readback.
    return round(float4(rgb, rgb, rgb, alpha) * 255.0f) / 255.0f;
}

float4 loadShafts(float2 tc)
{
    const float4 value = source_texture.Load(int3(tc * input_res.xy, 0));
    // Recover the UNORM8 sample from its FP16 representation before filtering.
    return round(value * 255.0f) / 255.0f;
}

float4 PSBlur(ScreenVertex input) : SV_Target
{
    const float len = 0.2f;
    const float NUM = 55 * len;
    float2 tc = input.uv;

    const float sun_dist = 180.0f / sqrt(1.0f - L_sun_dir_w.y * L_sun_dir_w.y);
    const float3 sun_pos_world = sun_dist * L_sun_dir_w.xyz + eye_position.xyz;
    const float4 sun_pos_projected = mul(m_VP, float4(sun_pos_world, 1.0f));
    const float2 sun_pos_screen = float2(sun_pos_projected.x + sun_pos_projected.w,
        sun_pos_projected.w - sun_pos_projected.y) * 0.5f / sun_pos_projected.w;
    float2 sun_vec_screen = sun_pos_screen - tc;
    const float angle_cos = dot(-eye_direction.xyz, normalize(L_sun_dir_w.xyz));
    const float aspect = 1.333f * input_res.y / input_res.x;
    const float ray_fade = saturate(saturate(angle_cos) *
        saturate(1.0f - saturate(length(sun_vec_screen * float2(1, aspect)) / ssss_params.w)));

    float4 accum = loadShafts(tc);
    sun_vec_screen *= angle_cos * ssss_params.z * ssss_params.y * len;
    [unroll] for (int i = 1; i < NUM; i++)
    {
        tc += sun_vec_screen;
        const float4 depth = loadShafts(tc);
        accum.xyz += depth.xyz * (1 - i / NUM);
    }
    accum /= NUM;

    float4 color = accum * 2.0f * float4(ray_fade.xxx, 1.0f);
    color.w += saturate(angle_cos * 0.1f + 0.9f) - 0.99999f;
    return round(saturate(color) * 255.0f) / 255.0f;
}
// E4 uses the measured null jitter_hq binding. R4 samples zero from it,
// making the dust multiplier 1. The native scene is pre-grade linear HDR;
// R4's postprocess0 at this point is already in its display color domain.
float4 PSFinal(ScreenVertex input) : SV_Target
{
    const float sun_dist = 180.0f / sqrt(1.0f - L_sun_dir_w.y * L_sun_dir_w.y);
    const float3 sun_pos_world = sun_dist * L_sun_dir_w.xyz + eye_position.xyz;
    const float4 sun_pos_projected = mul(m_VP, float4(sun_pos_world, 1.0f));
    const float2 sun_pos_screen = float2(sun_pos_projected.x + sun_pos_projected.w,
        sun_pos_projected.w - sun_pos_projected.y) * 0.5f / sun_pos_projected.w;
    const float2 delta = sun_pos_screen - input.uv;
    const float2 direction = any(delta) ? normalize(delta) : float2(0, 0);
    const float2 offset = direction.yx * input_res.zw;

    // E3 keeps R4's UNORM8 quantization in the existing FP16 intermediate.
    float3 shafts = source_texture.Sample(rt_linear, input.uv).xyz * 0.5f;
    shafts += source_texture.Sample(rt_linear, input.uv + offset).xyz * 0.25f;
    shafts += source_texture.Sample(rt_linear, input.uv - offset).xyz * 0.25f;
    const float3 img = scene_texture.Sample(rt_linear, input.uv).xyz;
    return float4(img + shafts * L_sun_color.xyz * (1.0f - img) * ssss_params.x, 1.0f);
}
)hlsl";
}
