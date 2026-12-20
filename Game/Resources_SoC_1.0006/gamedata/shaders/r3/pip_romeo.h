#ifndef PIP_ROMEO_H
#define PIP_ROMEO_H
// Stan aktora: szklo, pole, ADS, skala. Stan HUD: glebokosc, zasloniecie po zdarzeniu, widocznosc, aktywnosc.
uniform float4 s3ds_pip_romeo;
uniform float4 s3ds_pip_romeo_view;
// x: czulosc pola w ruchu, yz: nieostrosc myszy i strzalu, w: 0 bez HUD, 1 + udzial geometrii
uniform float4 pip_romeo_fx;

bool romeo_active()
{
    return s3ds_pip_params.y > 0.5 && (s3ds_pip_romeo.z > 0.5 || s3ds_pip_romeo.w > 0.001);
}
bool romeo_field_on() { return romeo_active() && s3ds_pip_romeo.y > 0.5; }
bool romeo_glass_on() { return romeo_active() && s3ds_pip_romeo.x > 0.5; }

// PSO i SUSAT. Silnik zeruje parametry muszli przy braku pozy celowania.
// Obraz i obie krawedzie korzystaja z tej samej wagi, takze po puszczeniu myszy.
float romeo_axis_weight(bool pupil3d)
{
    return pupil3d && romeo_field_on() ? saturate(pip_romeo_fx.w - 1.0) : 0.0;
}

struct RomeoView
{
    float2 offset;
    float opening;
    float passage;
    float focus;
    float scale;
    float tube;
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
    float impact = saturate(s3ds_pip_romeo_view.y);
    float reach = saturate(depth / 0.045);
    float model = saturate(s3ds_pip_romeo.w);
    v.opening = s3ds_pip_romeo_view.w > 0.5 ? saturate(s3ds_pip_romeo_view.z) : smoothstep(0.24,0.87,model);
    v.tube = smoothstep(0.025,0.38,model);
    float lenEye = length(local);
    float sensitivity = lerp(1.0, 0.42, reach);
    float eccentricity = lenEye * sensitivity;
    // Obudowa porusza sie mocniej od obrazu. Znak i scena maja ten sam punkt odniesienia.
    v.offset = 0.82 * local * sensitivity / max(1.0, lenEye);
    float2 q = 2.0 * (coord - 0.5);
    // Zmieniamy odchylenie w plaszczyznie przeslony. UV i znak zachowuja
    // wspolny punkt odniesienia z #366, niezalezny od czulosci pola.
    float gain = pip_romeo_fx.w > 0.5 ? pip_romeo_fx.x : 1.0;
    float2 centre = (0.91 * v.offset - 0.12 * tangent) * gain;
    float2 kick = float2(0.16, -0.61) * impact;
    // Dwa zachodzace na siebie otwory. Przy oddaleniu najpierw widac waski wycinek.
    float radius = lerp(0.055, 1.15, v.opening) - 0.19 * reach * v.opening;
    float2 travel = float2(0.0, 0.29) * (1.0 - v.opening);
    float dist = length(q - centre - travel - kick);
    float inner = 1.0 - smoothstep(radius - 0.21, radius, dist);
    float outer = 1.0 - smoothstep(0.92, 1.11, length(q + 0.27 * centre));
    // Polowa krycia na ostrym brzegu wypada przy radius - 0.105.
    // Przeciwlegly gradient ma 60% glebokosci tego sierpa na srednicy.
    // Bez kierunku i przy zamknietym tunelu nie dodajemy drugiej maski.
    float separation = length(centre);
    float hardDepth = max(0.0, 1.0 + separation - (radius - 0.105));
    float softDepth = 0.60 * hardDepth * smoothstep(0.0,0.07,separation) * v.opening;
    float2 opposite = centre * (softDepth / max(separation,1e-5));
    // Porownujemy obie krawedzie przy identycznym kryciu 50%.
    // Szerokosc przejscia rosnie z wychyleniem bez przesuwania jego srodka.
    float soft = smoothstep(1.0 - 0.65*softDepth,1.0 + max(0.65*softDepth,1e-4),length(q+opposite));
    outer = min(outer, 1.0 - soft);
    float offAxis = max(smoothstep(0.26,0.68,eccentricity*min(1.0,gain)),
                        smoothstep(0.90,1.60,separation));
    float closed = max(offAxis, smoothstep(0.44, 1.0, impact));
    v.passage = inner * outer * smoothstep(0.0, 0.19, v.opening) * (1.0 - closed);
    // Strzal pozostaje widoczny rowniez w ruchu. Obie obwiednie zanikaja osobno.
    float2 defocus = saturate(pip_romeo_fx.yz);
    v.focus = pip_romeo_fx.w > 0.5 ? 1.0 - (1.0-defocus.x)*(1.0-defocus.y)
                                  : max(closed, smoothstep(0.12,0.53,eccentricity));
    v.scale = 1.0 + 0.28 * reach + 0.12 * (1.0 - v.opening);
    return v;
}

float2 romeo_uv(float2 coord, RomeoView v, float2 a, float2 b, float det, float resolution, float zoom)
{
    float2 uv = lg_pixels(coord - 0.5 - 0.5 * v.offset, a, b, det) * screen_res.zw;
    return 0.5 + s3ds_pip_axis.xy + uv * (resolution * v.scale / max(zoom,0.01));
}

// Zalamane probkowanie i rozsuniecie kanalow tylko w pierscieniu.
// Kolor smugi pochodzi z probek PiP w tym samym sektorze, z odjeciem jednolitego tla.
float3 romeo_front(float2 uv, float2 coord, float2 a, float2 b, float det, float scale, float focus)
{
    float2 q = 2.0 * (coord - 0.5);
    float r = length(q);
    float2 normal = q / max(r, 1e-5);
    float2 px = screen_res.zw * scale;
    float2 radial = lg_pixels(normal * 0.5,a,b,det) * px;
    float2 across = lg_pixels(float2(-normal.y,normal.x)*0.5,a,b,det) * px;
    float band = saturate((r - 0.79) / 0.21);
    float2 sampleUV = uv - radial * (0.145 * band * band * (0.32 + 0.68 * band));
    float3 col = s_prev_frame.SampleLevel(smp_base, saturate(sampleUV), 0).rgb;
    [branch] if (focus > 0.001)
    {
        // Promien szkla w pikselach z pochodnych UV. Skala PiP jak dla sceny.
        // Pary probek nie przesuwaja srodka obrazu. Znak jest skladany pozniej.
        float lensRadius = 0.5 * rsqrt(max(abs(det),1e-14));
        float blurRadius = min(0.055 * lensRadius,0.015 * screen_res.y) * focus;
        float2 spread = px * blurRadius;
        float3 soft = col;
        float weight = 1.0;
        [unroll] for (int j=0; j<10; ++j)
        {
            float angle = float(j) * 2.39996323;
            float r2 = (float(j)+0.5)*0.1;
            float2 tap = spread * float2(cos(angle),sin(angle)) * sqrt(r2);
            float w = 1.0 - 0.6*r2;
            soft += w * (s_prev_frame.SampleLevel(smp_base,saturate(sampleUV+tap),0).rgb +
                         s_prev_frame.SampleLevel(smp_base,saturate(sampleUV-tap),0).rgb);
            weight += 2.0*w;
        }
        col = lerp(col,soft/weight,smoothstep(0.0,1.0,blurRadius));
    }
    [branch] if (band > 0.0 && band < 1.0)
    {
        float2 dispersion = radial * (0.012 * band * band);
        float red = s_prev_frame.SampleLevel(smp_base, saturate(sampleUV + dispersion), 0).r;
        float blue = s_prev_frame.SampleLevel(smp_base, saturate(sampleUV - dispersion), 0).b;
        col.rb = lerp(float2(red,blue),col.rb,saturate(focus*1.6));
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
    float wall = 1.0 - smoothstep(0.0, 0.12, abs(length(2.0*d) - (0.15 + 0.84*v.opening)));
    surface *= 1.0 + 0.45 * wall * (1.0 - v.opening);
    return lerp(scene, lerp(surface, scene, v.passage), v.tube);
}
#endif
