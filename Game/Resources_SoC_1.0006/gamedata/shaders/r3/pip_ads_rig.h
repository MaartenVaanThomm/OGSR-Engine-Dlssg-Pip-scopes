#ifndef PIP_ADS_RIG_H
#define PIP_ADS_RIG_H

// xyz: neutral eye carried by the weapon, relative to the displayed eye, metres.
// w: signed ADS progress (negative keeps stock pupil and dispersion).
uniform float4 pip_ads_eye;
uniform float4 pip_ads_axis; // control ray offsets from centre in screen and unscaled PiP UV

struct AdsLens
{
    bool valid;
    bool pupil;
    float2 mark;
    float2 screen;
    float transmission;
};

AdsLens ads_lens(float2 uv, float2 pixel, float3 viewPos, float2 a, float2 b, float det, bool optical)
{
    AdsLens o;
    o.valid = optical && abs(pip_ads_eye.w) > .0001 && abs(det) > 1e-14;
    o.pupil = o.valid && pip_ads_eye.w > 0;
    o.mark = uv;
    o.screen = .5;
    o.transmission = 1;
    float3 dx = ddx(viewPos), dy = ddy(viewPos);
    if (!o.valid) return o;

    // Share one registration for the reticle and the PiP texel under its centre.
    float2 fromCentre = lg_pixels(uv-.5,a,b,det);
    float2 centre = (pixel-fromCentre)*screen_res.zw;
    float2 control = .5+pip_ads_axis.xy;
    o.screen = lerp(control,centre,.38);
    float2 delta = pixel-o.screen*screen_res.xy;
    o.mark = .5+a*delta.x+b*delta.y;
    if (!o.pupil) return o;

    // Local tangents per unit UV. The relative eye is independent of mesh diameter
    // and of the HUD's non-world FOV. Retain the axis orientation of mirrored UVs.
    float3 U = (dx*b.y-dy*a.y)/det;
    float3 V = (dy*a.x-dx*b.x)/det;
    float3 N = cross(U,V);
    N *= (N.z < 0 ? -1.0 : 1.0)*rsqrt(max(dot(N,N),1e-16));
    float3 e = pip_ads_eye.xyz;
    float relief = dot(N,e);
    float2 off = float2(dot(e,U)*rsqrt(max(dot(U,U),1e-12)),dot(e,V)*rsqrt(max(dot(V,V),1e-12)));
    float2 residual = a*(pixel.x-fromCentre.x-control.x*screen_res.x)
                    + b*(pixel.y-fromCentre.y-control.y*screen_res.y);
    // Small additional displacement from the actual animated ocular silhouette.
    float2 shift = -off/.019 - .45*residual;
    float axial = abs(relief)/.034;
    float eccentricity = length(shift);
    float opening = smoothstep(.34,.96,pip_ads_eye.w);
    float2 q = 2*(uv-.5);
    float radius = lerp(.13,1.14,opening)/(1+.42*axial);
    float aperture = 1-smoothstep(radius-.22,radius,length(q-shift));
    float tube = 1-smoothstep(.87,1.08,length(q+.28*shift));
    float cutoff = smoothstep(.64,1.22,length(float2(eccentricity,.88*axial)));
    o.transmission = saturate(aperture*tube*opening*(1-cutoff));
    return o;
}

// An elliptical footprint spreads highlights along the rim. Spectral displacement
// is radial and leaves the central sight picture unchanged. Reuse the PiP clamp.
float3 ads_periphery(float2 uv, float radius, float2 dir, float scale, float2 a, float2 b, float det)
{
    float u = saturate((radius-.49)/.51);
    float fade = u*u;
    float bend = .5*PIP_GLASS_BEND*fade*(.34+.66*fade);
    float2 side = float2(-dir.y,dir.x);
    float3 sum = 0, norm = 0;
    [loop] for (int i=0;i<32;++i)
    {
        float sp = 2*(float(i)+.5)/32-1;
        float angle = 2.39996323*float(i);
        float2 spread = (dir*(.002*cos(angle))+side*(.010*sin(angle)))*sqrt((float(i)+.5)/32);
        float2 offset = -dir*bend*(1+PIP_GLASS_DISPERSION*sp)+spread*fade;
        float2 tc = uv+lg_pixels(offset,a,b,det)*scale*screen_res.zw;
        float3 c = pip_prev_sample0(clamp(tc,.002,.998)).rgb;
        float lum = max(0,dot(c,float3(.2126,.7152,.0722)));
        float3 w = (.1+saturate(float3(.45-sp,1-abs(sp),.45+sp)))*(1+.25*lum);
        sum += c*w;
        norm += w;
    }
    return sum/max(norm,1e-4);
}
#endif
