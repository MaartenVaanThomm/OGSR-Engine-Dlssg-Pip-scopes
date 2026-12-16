#ifndef PIP_ROMEO_H
#define PIP_ROMEO_H
// Stan aktora: szklo, pole, ADS, skala. Stan HUD: glebokosc, pion impulsu, widocznosc, aktywnosc.
uniform float4 s3ds_pip_romeo;
uniform float4 s3ds_pip_romeo_view;

bool romeo_active()
{
    return s3ds_pip_params.y > 0.5 && (s3ds_pip_romeo.z > 0.5 || s3ds_pip_romeo.w > 0.0 ||
                                        s3ds_pip_romeo_view.w > 0.5);
}
bool romeo_field_on() { return romeo_active() && s3ds_pip_romeo.y > 0.5; }
bool romeo_glass_on() { return romeo_active() && s3ds_pip_romeo.x > 0.5; }

struct RomeoView
{
    float2 offset;
    float opening;
    float passage;
    float focus;
    float scale;
};

// Pozycja srodka kadru w lokalnej plaszczyznie szkla. Pochodne uwzgledniaja obrot modelu.
// Ten sam punkt odniesienia dla paralaksy, sceny i znaku. Bez zewnetrznej kalibracji muszli.
RomeoView romeo_view(float2 coord, float2 pixel, float2 dx, float2 dy, float det, float2 tangent)
{
    RomeoView v;
    float2 delta = 0.5 * screen_res.xy - pixel;
    float2 eye = 2.0 * (coord - 0.5 + delta.x * dx + delta.y * dy);
    float2 local = (abs(det) > 1e-14) ? eye : float2(0,0);
    float depth = max(s3ds_pip_romeo_view.x, 0.0);
    float impact = saturate(abs(s3ds_pip_romeo_view.y) * 112.0);
    float reach = saturate(depth / 0.045);
    float weight = s3ds_pip_romeo_view.w > 0.5 ? s3ds_pip_romeo_view.z : smoothstep(0.42,0.93,s3ds_pip_romeo.w);
    v.opening = s3ds_pip_romeo.z > 0.5 ? weight : 0.0;
    float lenEye = length(local);
    float sensitivity = lerp(1.0, 0.42, reach);
    float eccentricity = lenEye * sensitivity;
    v.offset = 0.5 * local * sensitivity / max(1.0, lenEye);
    float occlusion = max(smoothstep(0.24,0.62,eccentricity), smoothstep(0.30,0.87,impact));
    float radius = 1.12 - 0.12 * reach - 0.24 * saturate(eccentricity);
    float2 projected = 2.0 * (coord - 0.5) - 1.32 * v.offset + tangent * 0.12;
    float aperture = 1.0 - smoothstep(radius - 0.31, radius, length(projected));
    v.passage = aperture * v.opening * (1.0 - occlusion);
    v.focus = max(occlusion, smoothstep(0.09,0.50,eccentricity));
    v.scale = 1.0 + 0.28 * reach;
    return v;
}

float2 romeo_uv(float2 coord, RomeoView v, float2 a, float2 b, float det, float resolution, float zoom)
{
    float2 uv = lg_pixels(coord - 0.5 - 0.5 * v.offset, a, b, det) * screen_res.zw;
    return 0.5 + s3ds_pip_axis.xy + uv * (resolution * v.scale / max(zoom,0.01));
}

// Bez petli dyspersji i powielania calej sceny. Brzeg zagina sie w waskim pasie.
// Kolor smugi pochodzi z probek PiP w tym samym sektorze, z odjeciem jednolitego tla.
float3 romeo_front(float2 uv, float2 coord, float2 a, float2 b, float det, float scale, float focus)
{
    float2 q = 2.0 * (coord - 0.5);
    float r = length(q);
    float2 normal = q / max(r, 1e-5);
    float2 px = screen_res.zw * scale;
    float2 radial = lg_pixels(normal * 0.5,a,b,det) * px;
    float2 across = lg_pixels(float2(-normal.y,normal.x)*0.5,a,b,det) * px;
    float band = saturate((r - 0.855) / 0.145);
    float2 sampleUV = uv - radial * (0.092 * band * band * band);
    float3 col = s_prev_frame.SampleLevel(smp_base, saturate(sampleUV), 0).rgb;
    [branch] if (focus > 0.01)
    {
        float2 spread = screen_res.zw * (1.0 + 4.0 * focus);
        float3 soft = s_prev_frame.SampleLevel(smp_base,saturate(sampleUV+spread),0).rgb;
        soft += s_prev_frame.SampleLevel(smp_base,saturate(sampleUV-spread),0).rgb;
        soft += s_prev_frame.SampleLevel(smp_base,saturate(sampleUV+float2(-spread.x,spread.y)),0).rgb;
        soft += s_prev_frame.SampleLevel(smp_base,saturate(sampleUV+float2(spread.x,-spread.y)),0).rgb;
        col = lerp(col,soft*0.25,focus*0.75);
    }
    [branch] if (band > 0.0 && band < 1.0)
    {
        float2 centre = uv - radial*r;
        float source = lerp(0.96,0.025,band);
        float3 mean = 0.0;
        float3 light = 0.0;
        [unroll] for (int i=-4;i<=4;++i)
        {
            float t = float(i) * 0.055;
            float2 ray = (radial + t * across) * rsqrt(1.0 + t*t);
            float3 tap = s_prev_frame.SampleLevel(smp_base,saturate(centre + ray * source),0).rgb;
            mean += tap / 9.0;
            light = max(light, tap * (1.0 - 0.026 * i*i));
        }
        float3 localLight = max(0.0, light - mean);
        float tint = max(light.r,max(light.g,light.b)) - min(light.r,min(light.g,light.b));
        float strength = lerp(0.16,1.0,smoothstep(0.05,0.3,tint));
        float fade = smoothstep(0.0,0.14,band) * (1.0-smoothstep(0.9,1.0,band));
        col = col * (1.0 - band*0.23) + localLight * fade * strength;
    }
    return col;
}

float3 romeo_composite(float3 scene, RomeoView v, float2 coord)
{
    // Pozostaw swiatlo otoczenia na powierzchni. Bez renderowania widoku za kamera.
    float2 d = coord - 0.5;
    float3 surface = (0.006 + 0.060 * saturate(L_ambient.rgb + L_hemi_color.rgb)) *
                     (1.0 - saturate(dot(d,d)*3.2)) * (1.0 - d.y);
    return lerp(surface, scene, v.passage);
}
#endif
