#ifndef PIP_ROMEO_H
#define PIP_ROMEO_H
// x - luk, y - przejscie pola, z - stan ADS, w - postep HUD.
uniform float4 s3ds_pip_romeo;

// Podczas wejscia pole otwiera sie od strony wynikajacej z polozenia modelu.
// Po wejsciu pozostaje geometria istniejacej przeslony. Warstwa szkla jest nakladana pozniej.
float romeo_field(float2 q, float2 view_xy)
{
    if (s3ds_pip_romeo.z < 0.5)
        return 0.0;
    float open_k = smoothstep(0.48, 0.76, s3ds_pip_romeo.w);
    float2 shift = clamp(view_xy * 2.5, -0.5, 0.5) * (1.0 - open_k);
    float d = length(q - shift);
    float aperture = lerp(-0.15, 1.18, open_k);
    return 1.0 - smoothstep(aperture - 0.13, aperture + 0.13, d);
}

// Srodek i wiekszosc pola pozostaja proste. Zagiecie zaczyna sie dopiero przy obrzezu.
bool romeo_glass_active()
{
    return s3ds_pip_romeo.x > 0.5 && s3ds_pip_romeo.z > 0.5;
}
float romeo_bend_start()
{
    return romeo_glass_active() ? 0.81 : PIP_GLASS_START;
}

// Rozciagnij waski wycinek PiP po obwodzie. Kierunek w lokalnych UV, a nie w pikselach ekranu.
// Nie ma drugiej kamery ani ustalonego koloru. Jednolite pole daje zerowy kontrast.
float4 romeo_arc(float2 tc, float radius, float r, float2 dir, float uv_scale, float2 a, float2 b, float det)
{
    float t = saturate((r - PIP_MIRROR_START) / max(1.0 - PIP_MIRROR_START, 0.001));
    float fade = smoothstep(0.0, 0.10, t) * (1.0 - smoothstep(0.90, 1.0, t));
    float src = lerp(0.91, 0.035, t);
    float2 step_uv = screen_res.zw * uv_scale;
    float2 origin = tc - lg_pixels(dir * radius, a, b, det) * step_uv;
    float2 tangent_uv = float2(-dir.y, dir.x);
    float3 acc = 0.0;
    float weight = 0.0;
    float avg = 0.0;
    float count_uv = 0.0;
    float peak = 0.0;
    [unroll] for (int j = -3; j <= 3; ++j)
    {
        float2 ray = normalize(dir + tangent_uv * (0.075 * j));
        float2 delta = lg_pixels(ray * 0.5, a, b, det) * step_uv;
        float spread = 1.0 - 0.075 * j * j;
        [unroll] for (int k = -1; k <= 1; ++k)
        {
            float2 uv = origin + delta * (src + k * 0.031);
            float valid = all(uv > 0.001) && all(uv < 0.999) ? 1.0 : 0.0;
            float3 c = max(0.0, s_prev_frame.SampleLevel(smp_base, saturate(uv), 0).rgb);
            float lum = max(c.r, max(c.g, c.b));
            float w = valid * spread * (1.0 - 0.30 * abs(k));
            float power_w = w * lum * lum * lum;
            acc += c * power_w;
            weight += power_w;
            peak = max(peak, lum * w);
            avg += lum * valid;
            count_uv += valid;
        }
    }
    float contrast = smoothstep(0.045, 0.32, peak - avg / max(1.0, count_uv));
    // Ogranicz drugi kontur na ciemnych liniach przecinajacych jasne niebo.
    float3 colour = acc / max(weight, 0.00001);
    float chroma = max(colour.r, max(colour.g, colour.b)) - min(colour.r, min(colour.g, colour.b));
    contrast *= lerp(0.18, 1.0, max(smoothstep(0.07, 0.30, chroma), smoothstep(0.82, 1.3, peak)));
    return float4(colour, fade * contrast);
}
#endif
