// Priority-one forward draws (vk_frame::Forward), written from R4's r3 shaders:
// water_regular (water.vs/water.ps, screenspace_water.h, screenspace_common.h,
// screenspace_common_ripples.h, screenspace_fog.h), vert and base_lplanes.
// SSFX_MODEXE is defined (check_screenspace.h); SSFX_FOG is sunDirection.w.
// No temporal jitter. Row vectors (p * M).
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

cbuffer Constants : register(b0)
{
    row_major float4x4 viewProjection;
    row_major float4x4 view;
    row_major float4x4 projection;
    float4 ambient;      // w: sky cube blend (L_ambient.w)
    float4 hemi;         // w: ssfx_is_underground
    float4 sunDirection; // w: SSFX_FOG
    float4 sunColor;     // w: rain_params.x
    float4 fogPlane;
    float4 fogColor;
    float4 fogParams;
    float4 eyeTime;      // eye_position, timers.x
    float4 skyColor;     // sky_color rgb, rotation
    float4 screen;       // w, h, 1/w, 1/h
};

Texture2D<float4> baseTex : register(t0);
Texture2D<float4> positionTex : register(t1);
Texture2D<float4> accumTex : register(t2);
Texture2D<float4> sceneTex : register(t3);
TextureCube<float4> skyCube0 : register(t4);
TextureCube<float4> skyCube1 : register(t5);
Texture2D<float4> normalTex : register(t6);
Texture2D<float4> noiseTex : register(t7);
Texture2D<float4> rainTex : register(t8);
Texture2D<float4> causticsTex : register(t9);

SamplerState pointClamp : register(s0); // smp_nofilter
SamplerState linearWrap : register(s1); // smp_linear
SamplerState baseSampler : register(s2); // smp_base

struct Input
{
    [[vk::location(0)]] float3 position : POSITION0;
    [[vk::location(1)]] float4 normal : NORMAL0;
    [[vk::location(2)]] float4 tangent : TANGENT0;
    [[vk::location(3)]] float4 binormal : BINORMAL0;
    [[vk::location(4)]] float4 color : COLOR0;
    [[vk::location(5)]] int2 uv : TEXCOORD0;
};

float2 baseUv(float2 uv, float du, float dv) { return (uv + float2(du, dv)) * (32.0f / 32768.0f); }

// raw.zyx is R4's unpack_D3DCOLOR of the colour; N is the unpacked normal.
float3 lighting(float4 color, float3 N, float hemiOcclusion)
{
    return color.zyx + hemi.xyz * (0.5f + 0.5f * N.y) * hemiOcclusion +
        sunColor.xyz * dot(N, -sunDirection.xyz) * color.w + ambient.xyz;
}

float ssfxFogging(float fog, float y)
{
    float height = smoothstep(8.0f, -8.0f, y) * 1.0f;
    return 1.0f - saturate(fog + height * (fog * 1.3f));
}

// ---- vert ----
struct VertexOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float3 light : COLOR0;
    float fog : TEXCOORD1;
};

VertexOut VSVertex(Input v)
{
    VertexOut o;
    float4 P = float4(v.position, 1.0f);
    o.position = mul(P, viewProjection);
    o.uv = baseUv(v.uv, v.tangent.w, v.binormal.w);
    // vert.vs does not swizzle the normal: x and z stay as packed.
    o.light = lighting(v.color, 2.0f * v.normal.xyz - 1.0f, v.normal.w);
    o.fog = saturate(dot(P, fogPlane));
    if (sunDirection.w != 0.0f)
        o.fog = ssfxFogging(1.0f - o.fog, v.position.y);
    return o;
}

float4 PSVertex(VertexOut i) : SV_Target0
{
    float4 base = baseTex.Sample(baseSampler, i.uv);
    float3 color = base.rgb * i.light * 2.0f;
    return float4(lerp(fogColor.rgb, color, i.fog), base.a * i.fog * i.fog);
}

// ---- base_lplanes ----
struct PlaneInput
{
    [[vk::location(0)]] float3 position : POSITION0;
    [[vk::location(1)]] float4 normal : NORMAL0;
    [[vk::location(2)]] float4 tangent : TANGENT0;
    [[vk::location(3)]] float4 binormal : BINORMAL0;
    [[vk::location(5)]] int2 uv : TEXCOORD0;
};
struct PlaneOut
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    float fade : COLOR0;
};

PlaneOut VSPlane(PlaneInput v)
{
    PlaneOut o;
    o.position = mul(float4(v.position, 1.0f), viewProjection);
    o.uv = baseUv(v.uv, v.tangent.w, v.binormal.w);
    // base_lplanes.vs: unpack_normal(Nh).zyx. The view rotation cancels in the dot.
    float3 n = (2.0f * v.normal.xyz - 1.0f).zyx;
    o.fade = abs(dot(normalize(v.position - eyeTime.xyz), normalize(n)));
    return o;
}

float4 PSPlane(PlaneOut i) : SV_Target0
{
    float4 base = baseTex.Sample(baseSampler, i.uv);
    return float4(base.rgb, base.a * i.fade);
}

// ---- water_regular ----
struct WaterOut
{
    float4 position : SV_Position;
    float2 tbase : TEXCOORD0;
    float4 tnorm : TEXCOORD1;
    float3 m1 : TEXCOORD2;
    float3 m2 : TEXCOORD3;
    float3 m3 : TEXCOORD4;
    float3 v2point : TEXCOORD5;
    float3 viewPos : TEXCOORD6;
    float3 light : COLOR0;
    float fog : TEXCOORD7;
};

float2 watermoveTc(float2 base, float2 p, float amp)
{
    float angle = eyeTime.w / 10.0f + dot(p, float2(0.2111f, 0.2333f) * amp);
    return base + amp * float2(sin(angle), cos(angle));
}

WaterOut VSWater(Input v)
{
    WaterOut o;
    float3 P = v.position;
    P.y += sin(eyeTime.w + dot(P, float3(0.11f, 0.13f, 0.07f) * 25.0f)) * (1.0f / 60.0f);
    o.position = mul(float4(P, 1.0f), viewProjection);
    o.viewPos = mul(float4(P, 1.0f), view).xyz;
    o.v2point = P - eyeTime.xyz;
    o.tbase = baseUv(v.uv, v.tangent.w, v.binormal.w);
    o.tnorm.xy = watermoveTc(o.tbase * 1.0f, P.xz, 0.15f);
    o.tnorm.zw = watermoveTc(o.tbase * 1.1f, P.xz, 0.55f);
    float3 N = 2.0f * v.normal.zyx - 1.0f;
    float3 T = 2.0f * v.tangent.zyx - 1.0f;
    float3 B = 2.0f * v.binormal.zyx - 1.0f;
    o.m1 = float3(T.x, B.x, N.x);
    o.m2 = float3(T.y, B.y, N.y);
    o.m3 = float3(T.z, B.z, N.z);
    o.light = lighting(v.color, N, v.normal.w);
    o.fog = saturate(dot(float4(v.position, 1.0f), fogPlane)); // the undisplaced point
    return o;
}

float depthAt(float2 uv) { return positionTex.SampleLevel(pointClamp, uv, 0).z; }

float2 viewToUv(float3 p)
{
    float4 clip = mul(float4(p, 1.0f), projection);
    return (clip.xy / clip.w) * float2(0.5f, -0.5f) + 0.5f;
}

struct Ray
{
    float2 start, pos, step;
    float length, zStart, zEnd;
};

float2 rayIntersect(Ray r)
{
    float alpha = length(r.pos - r.start) / r.length;
    float depthRay = (r.zStart * r.zEnd) / lerp(r.zEnd, r.zStart, alpha);
    float depthScene = depthAt(r.pos);
    return float2(depthRay - depthScene, depthScene);
}

// SSFX_ssr_water_ray at quality 1: 16 march steps, 2 refinements, thickness 3.
float3 traceRay(float3 startVs, float3 dirVs, float noise)
{
    float3 endVs = startVs + dirVs * 150.0f;
    Ray r;
    r.zStart = startVs.z;
    r.zEnd = endVs.z;
    r.start = viewToUv(startVs);
    float2 diff = viewToUv(endVs) - r.start;
    r.step = diff / 16.0f;
    r.length = length(diff);
    r.pos = r.start + r.step * noise;
    float originalX = r.step.x;
    float startDepth = depthAt(r.start);
    float3 behind = 0.0f;

    [loop]
    for (int st = 1; st <= 16; ++st)
    {
        if (r.pos.y < 0.0f || r.pos.y > 1.0f)
            return 0.0f;
        float2 hor = r.pos.x > 0.5f ? float2(1.0f, -0.1f) : float2(-0.1f, 1.0f);
        r.step.x = originalX * lerp(hor.x, hor.y, saturate(r.pos.x * 2.0f));

        float2 check = rayIntersect(r);
        bool noWeaponSky = check.y > 1.3f;
        check.x *= noWeaponSky;

        if (check.x > 0.0f)
        {
            if (check.x <= 3.0f || startDepth + 40.0f < check.y)
                return float3(r.pos, check.y);
            float2 previousPos = r.pos, previousStep = r.step;
            float previousSign = -1.0f;
            [loop]
            for (int x = 0; x < 2; ++x)
            {
                if (sign(check.x) != previousSign)
                {
                    r.step *= -0.5f;
                    previousSign = sign(check.x);
                }
                r.pos += r.step;
                check = rayIntersect(r);
                if (abs(check.x) <= 3.0f)
                    return float3(r.pos, check.y);
            }
            r.pos = previousPos;
            r.step = previousStep;
        }
        else
        {
            behind = float3(r.pos, check.y);
            behind *= (startDepth - 2.0f < check.y) && noWeaponSky;
        }
        bool through = !noWeaponSky && check.y > 0.01f && st > 16 * 0.4f;
        r.pos += r.step * (1.0f + 2.5f * through);
    }
    return behind;
}

float3 skyReflection(float3 dir)
{
    float s, c;
    sincos(-skyColor.w, s, c);
    float3 d = float3(c * dir.x + s * dir.z, dir.y, -s * dir.x + c * dir.z);
    d.y = (d.y - max(cos(d.x) * 0.65f, cos(d.z) * 0.65f)) * 2.1f;
    d.y -= -0.35f;
    float3 sky0 = skyCube0.SampleLevel(baseSampler, d, 0).xyz;
    float3 sky1 = skyCube1.SampleLevel(baseSampler, d, 0).xyz;
    return saturate(skyColor.bgr * 3.0f) * lerp(sky0, sky1, ambient.w);
}

float2 processRipples(float4 ripples, float speed)
{
    float2 n = ripples.yz * 2.0f - 1.0f;
    float phase = frac(ripples.w + eyeTime.w * speed);
    float frequency = clamp((phase - 1.0f + ripples.x) * 15.0f, 0.0f, 4.0f);
    float factor = saturate(0.7f - phase) * ripples.x * sin(frequency * 3.141592f);
    factor *= smoothstep(4.0f, 0.0f, frequency);
    return n * (factor * 1.25f);
}

// ssfx_rain_ripples; 0 beyond 15 m.
float2 rainRipples(float2 uv, float intensity, float depth)
{
    float fade = 15.0f - depth;
    float4 layer0 = rainTex.Sample(linearWrap, uv);
    float4 layer1 = rainTex.Sample(linearWrap, uv * 0.61f + float2(0.5f, 0.25f));
    float4 layer2 = rainTex.Sample(linearWrap, uv * 0.87f + float2(0.31f, 0.5f));
    float2 result = processRipples(layer0, 1.05f * intensity) + processRipples(layer1, 1.31f * intensity) +
        processRipples(layer2, 1.58f * intensity);
    return fade < 0.0f ? float2(0.0f, 0.0f) : clamp(result * (fade * 0.0666f), -1.0f, 1.0f);
}

float4 PSWater(WaterOut i) : SV_Target0
{
    float3 Pv = i.viewPos;
    float2 uv = i.position.xy * screen.zw;

    float3 n0 = normalTex.Sample(baseSampler, i.tnorm.xy).xyz;
    float3 n1 = normalTex.Sample(baseSampler, i.tnorm.zw).xyz;
    float3 basenormal = ((n0 + n1) * 0.5f) * 2.0f - 1.0f;
    basenormal += 0.1f;

    float3 worldSurface = mul((float3x3)view, Pv); // eye-relative world
    float2 ripples = rainRipples((worldSurface.xz + eyeTime.xz) * 0.13f,
        clamp(sunColor.w * 1.6f, 0.65f, 1.0f), depthAt(uv));
    if (sunColor.w > 0.0f)
        basenormal.xy += ripples;

    float3 Navg = normalize(basenormal);
    float2 nScr = normalize(float3(basenormal.xy * 0.05f, basenormal.z)).xy;
    float2 refraction = nScr * (Pv.z < depthAt(uv + nScr) ? 1.0f : 0.0f);
    float shadows = saturate(accumTex.SampleLevel(pointClamp, uv + refraction, 0).r * 2000.0f);

    float3 Nw = normalize(float3(dot(i.m1, Navg), dot(i.m2, Navg), dot(i.m3, Navg)));
    float3 v2point = normalize(i.v2point);
    float3 vreflect = reflect(v2point, Nw);
    float3 eyedir = normalize(Pv);
    float3 Nv = normalize(mul(Nw, (float3x3)view));

    float3 NN = normalize(float3(basenormal.xy * 0.15f, basenormal.z));
    float noise = noiseTex.Sample(linearWrap, i.tbase * 0.05f + NN.xy).b * 1.5f;
    float3 wreflect = reflect(eyedir, Nv);
    float edgeFade = step(dot(-eyedir, wreflect), 0.0f);
    float3 hit = 0.0f;
    if (edgeFade > 0.02f)
        hit = traceRay(Pv, wreflect, noise);
    float3 reflection = skyReflection(vreflect) * (hemi.w != 0.0f ? 0.0f : 1.0f);
    if (hit.x != 0.0f && hit.y != 0.0f)
    {
        float3 ray = sceneTex.SampleLevel(pointClamp, hit.xy, 0).rgb;
        float fog = 1.0f - saturate((length(float3(Pv.xy, hit.z)) * fogParams.w + fogParams.x) * 1.4f);
        reflection = lerp(reflection, ray, saturate(hit.y * 5.0f * edgeFade * fog));
    }

    float fresnel = saturate(dot(vreflect, v2point));
    float fresnelAmount = fresnel * fresnel * fresnel;
    float2 nTex = normalize(float3(basenormal.xy * 0.2f, basenormal.z)).xy;

    float bottomZ = depthAt(uv + refraction);
    float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    float3 bottomView = float3(bottomZ * (ndc.x * projection[2][3] - projection[2][0]) / projection[0][0],
        bottomZ * (ndc.y * projection[2][3] - projection[2][1]) / projection[1][1], bottomZ);
    float3 worldBottomRelative = mul((float3x3)view, bottomView);
    float3 worldBottom = worldBottomRelative + eyeTime.xyz;

    float t = eyeTime.w;
    float3 ca0 = saturate(causticsTex.Sample(baseSampler,
        worldBottom.xz * 0.19f + float2(t * 0.1f, 0.0f) + nScr).rgb - 0.1f);
    float3 ca1 = saturate(causticsTex.Sample(baseSampler,
        worldBottom.xz * 0.11f + float2(-t * 0.07f, 0.2f) + nScr).rgb - 0.1f);
    float3 caustics = min(ca0, ca1) * shadows * 0.25f;

    float waterDepth = worldSurface.y - worldBottomRelative.y;
    float waterFog = exp(min(waterDepth, 40.0f)) - 1.0f;

    float3 scene = sceneTex.SampleLevel(pointClamp, uv + refraction, 0).rgb;
    float3 base = baseTex.Sample(baseSampler, (worldSurface.xz + eyeTime.xz) * 0.1f + nTex).rgb * i.light;
    float3 turbidity = lerp(base, scene, smoothstep(2.0f, -3.0f, waterFog));
    float3 acc = lerp(turbidity, reflection, fresnelAmount * 0.5f);
    acc += caustics * smoothstep(2.5f, 0.0f, waterFog) * saturate(waterFog * 3.0f);

    float3 Nf = normalize(float3(Nw.x, Nw.y * 0.2f, Nw.z));
    float3 specular = sunColor.rgb * pow(abs(dot(normalize(v2point + sunDirection.xyz), Nf)), 512.0f) * 6.0f;
    acc += specular * shadows;

    float fogging = sunDirection.w != 0.0f ? ssfxFogging(1.0f - i.fog, worldSurface.y) : i.fog;
    acc = lerp(fogColor.rgb, acc, fogging);
    float border = smoothstep(0.0f, 0.1f, waterDepth);
    return float4(acc, fogging * fogging * border);
}
