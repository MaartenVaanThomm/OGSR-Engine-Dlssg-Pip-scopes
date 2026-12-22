#ifndef PIP_ADS_RIG_H
#define PIP_ADS_RIG_H

// xyz: neutral eye carried by the weapon, relative to the displayed eye, metres.
// w: signed ADS progress (negative keeps stock pupil and dispersion).
uniform float4 pip_ads_eye;
uniform float4 pip_ads_axis; // control ray offsets from centre in screen and unscaled PiP UV

uniform float4 pip_ads_track; // measured eye UV displacement, signed relief error, fitted radius (m)

// Fraction of the eye disc that receives light. Both areas are in units of R^2.
float ads_overlap(float d, float exitR, float eyeR)
{
    if (d >= exitR+eyeR) return 0;
    if (d <= exitR-eyeR) return 1;
    float a = (d*d+eyeR*eyeR-exitR*exitR)/max(2*d,1e-6);
    float h = sqrt(max(eyeR*eyeR-a*a,0.0));
    float inner = eyeR*eyeR*acos(clamp(a/eyeR,-1.0,1.0));
    float outer = exitR*exitR*acos(clamp((d-a)/exitR,-1.0,1.0));
    return saturate((inner+outer-d*h)/(3.14159265*eyeR*eyeR));
}

struct AdsLens
{
    bool valid;
    bool pupil;
    float2 mark;
    float2 screen;
    float transmission;
    float3 wall;
};

AdsLens ads_lens(float2 uv, float2 pixel, float3 viewPos, float2 a, float2 b, float det, bool optical)
{
    AdsLens o;
    o.valid = optical && abs(pip_ads_eye.w) > .0001 && abs(det) > 1e-14;
    o.pupil = o.valid && pip_ads_eye.w > 0;
    o.mark = uv;
    o.screen = .5;
    o.transmission = 1;
    o.wall = 0;
    float3 dx = ddx(viewPos), dy = ddy(viewPos);
    // On a tilted plane UV is rational in screen position. UV/Z is affine.
    // Its zero crosses at the projected centre for every pixel on the plane.
    float invZ = rcp(max(.001,viewPos.z));
    float2 weighted = (uv-.5)*invZ;
    float2 ax = ddx(weighted), ay = ddy(weighted);
    float projectDet = ax.x*ay.y-ay.x*ax.y;
    if (!o.valid) return o;

    float2 fromCentre = lg_pixels(uv-.5,a,b,det);
    if (viewPos.z > .001 && abs(projectDet) > 1e-14)
        fromCentre = lg_pixels(weighted,ax,ay,projectDet);
    float2 centre = (pixel-fromCentre)*screen_res.zw;
    float2 control = .5+pip_ads_axis.xy;
    float seating = smoothstep(.32,.94,abs(pip_ads_eye.w));
    o.screen = lerp(centre,control,.62*seating);
    float2 delta = pixel-o.screen*screen_res.xy;
    o.mark = .5+a*delta.x+b*delta.y;
    if (!o.pupil) return o;

    // Local tangents per unit UV. The relative eye is independent of mesh diameter
    // and of the HUD's non-world FOV. Retain the axis orientation of mirrored UVs.
    float3 U = (dx*b.y-dy*a.y)/det;
    float3 V = (dy*a.x-dx*b.x)/det;
    U *= rsqrt(max(dot(U,U),1e-12));
    V -= U*dot(U,V);
    V *= rsqrt(max(dot(V,V),1e-12));
    float3 N = cross(U,V);
    N *= (N.z < 0 ? -1.0 : 1.0)*rsqrt(max(dot(N,N),1e-16));
    float3 e = pip_ads_eye.xyz;
    float relief = dot(N,e);
    float2 off = float2(dot(e,U),dot(e,V));
    float2 residual = a*(pixel.x-fromCentre.x-control.x*screen_res.x)
                    + b*(pixel.y-fromCentre.y-control.y*screen_res.y);
    // The fitted mesh already includes the pose, the recoil animation and the
    // displayed eye. Use the HUD estimate only if an unambiguous fit is unavailable.
    bool fitted = pip_ads_track.w > .0001;
    float R = fitted ? clamp(pip_ads_track.w,.007,.018) : .011;
    float2 decentre = fitted ? pip_ads_track.xy/R : -off/R-.42*residual;
    float dz = fitted ? pip_ads_track.z : relief;
    float axial = abs(dz)/(dz < 0 ? .032 : .048);
    float opening = smoothstep(.27,.96,pip_ads_eye.w);
    float2 q = 2*(uv-.5);
    float eyeR = .29;
    float exitR = lerp(.75,.49,saturate(axial));
    float2 field = q*(exitR-eyeR)*.96;
    float admitted = ads_overlap(length(field-decentre),exitR,eyeR);
    float gate = (1-smoothstep(.72,1.04,axial))*(1-smoothstep(1.02,1.38,length(decentre)));

    // Two openings at different depths reveal the tube on the side opposite the eye.
    float2 farQ = q-.66*decentre;
    float farR = lerp(.09,1.11,opening)/(1+.58*axial);
    float through = 1-smoothstep(farR-.14,farR+.015,length(farQ));
    float nearEdge = 1-smoothstep(.94,1.04,length(q+.14*decentre));
    o.transmission = saturate(nearEdge*through*admitted*gate*opening);

    // Recessed baffles follow the moving far aperture. Keep the ocular surface
    // above this layer. When the optical path is lost, the tube falls to black.
    float h = saturate((length(farQ)-farR+.12)/max(.18,1.16-farR+.55*length(decentre)));
    float ring = 6.2831853*6.0*(h+.16*h*(1-h));
    float rib = .5+.5*cos(ring)*saturate(1-.15*fwidth(ring));
    float shade = saturate(.54-.30*farQ.y+.12*farQ.x);
    float edgeLight = .24+.63*shade+.13*nearEdge;
    float tubeLight = (.009+.057*h)*(.45+.55*rib)*edgeLight;
    o.wall = float3(.002,.0022,.0025)+float3(.88,.94,1)*tubeLight*gate*smoothstep(.1,.55,opening);
    return o;
}

// Independent scene warp and spectral roll-off. The bounded scene displacement
// vanishes at the rim. Only the outer meniscus turns the image back on itself.
float3 ads_periphery(float2 uv, float radius, float2 dir, float scale, float2 a, float2 b, float det, float2 mark)
{
    // At steep incidence the mark itself can cross into the meniscus.
    // Keep the PiP texel under it registered, without straightening the entire rim.
    float bend = smoothstep(.008,.065,length(mark-.5));
    float r2 = radius*radius;
    float t = saturate((radius-.38)/.62);
    float roll = t*t;
    float warp = (1-r2)*radius*(.13*r2+.18*roll)*smoothstep(0,.38,t);
    float curve = .5*(warp+.47*roll*(.42+.58*roll));
    float width = .20*roll*roll;
    float2 tangent = float2(-dir.y,dir.x);
    float3 sum = 0, norm = 0;
    float3 arcs = 0;
    float lightWeight = 0;
    [loop] for (int i=0;i<24;++i)
    {
        float sp = 2*(float(i)+.5)/24-1;
        float angle = (frac((float(i)+.5)*.61803399)-.5)*2*width;
        float sine,cosine;
        sincos(angle,sine,cosine);
        float2 radial = cosine*dir+sine*tangent;
        float2 offset = radial*(.5*radius-curve*(1+.23*sp))-.5*radius*dir;
        float2 tc = uv+lg_pixels(offset,a,b,det)*(scale*bend)*screen_res.zw;
        float3 c = pip_prev_sample0(clamp(tc,.002,.998)).rgb;
        float3 w = .025+saturate(float3(.4-1.6*sp,1-1.55*abs(sp),.4+1.6*sp));
        sum += c*w;
        norm += w;
        // Redistribute bright samples along their own sector, preserving hue.
        float luma = max(0,dot(c,float3(.2126,.7152,.0722)));
        float energy = 1+12*luma*luma;
        arcs += c*energy;
        lightWeight += energy;
    }
    return lerp(sum/max(norm,1e-4),arcs/max(lightWeight,1e-4),.45*roll*roll);
}
#endif
