#ifndef PIP_ADS_RIG_H
#define PIP_ADS_RIG_H

// xyz: neutral eye carried by the weapon, relative to the displayed eye, metres.
// w: signed ADS progress (negative keeps stock pupil and dispersion).
uniform float4 pip_ads_eye;
uniform float4 pip_ads_axis; // control ray offsets from centre in screen and unscaled PiP UV

uniform float4 pip_ads_track; // measured eye UV displacement, signed relief error, fitted radius (m)

uniform float4 pip_ads_meta; // y = aperture, w = actual capture / primary projection scale
// y: 0/1 legacy, 2/3 direct (approach/seated).
// zw: legacy walk UV, or direct pupil power and objective distance in metres.
uniform float4 pip_ads_stage;
uniform float4 pip_ads_warp;   // fisheye, outer field, start radius, exponent
uniform float4 pip_ads_motion; // master warp, shared image and ink throw in radii, scene blur radius at 1080p
uniform float4 pip_ads_capture; // valid rectangle centre, display / target dimensions
uniform float4 pip_ads_objective; // projected HUD position, plane depth and fit flag
uniform float4 pip_ads_pupil_extra; // xy: excess travel (m), z: sustained turn, w: current turn travel (m)
uniform float4 pip_scope_light_loss; // x: fraction lost by the glass, independent of the pupil and reticle

float pip_scope_transmission()
{
    return 1.0-saturate(pip_scope_light_loss.x);
}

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
    float3 transmission;
    float ink; // opacity of the late mark, independent of the tube
    float3 opticalEye;
    float magnification;
};

// The displayed eye relative to the carried neutral, in ocular U and V.
// The sensitivity detent changes pupil transmission only. It never rescales
// the capture, reticle or glass effects. Reference diameters are in mm.
float ads_pupil_gain(float power)
{
    const float objective = 24.0;
    const float eye = 2.76;
    return clamp((objective+eye)/(objective/max(power,1.0)+eye),1.0,10.0);
}

static const float ads_source_radius = .019236916;
float2 ads_source_view(float3 ray)
{
    ray *= rsqrt(max(dot(ray,ray),1e-14));
    return float2(dot(ray,float3(-.99998532,.00395257,.00370554)),
                  dot(ray,float3(-.00396825,-.99998317,-.00423280)));
}

// Slop-Ray 51b9a3a4, selected_cb.bin [16..22]. The scene uses the RGB
// products. Only the late reticle uses their arithmetic mean.
float3 ads_stop_profile(float d, float3 inverseRadius, float3 slope)
{
    float3 t = max(0, 1-d*inverseRadius)*slope;
    return 1-exp(-t*t);
}

float3 ads_turn_pupil(float2 p, float3 pupilEye, float2 lever)
{
    // Both p and the carried eye use the mesh U,V axes. In the source
    // frame X is mirrored and V runs down. The objective has already
    // moved with the eye. Subtracting the reticle offset here doubles it.
    float2 v = ads_source_view(pupilEye+float3(2*ads_source_radius*p,0));
    float d1 = 3.0003*length(p+lever.x*v);
    float d2 = 3.0003*length(p+lever.y*v);
    float3 t1 = ads_stop_profile(d1,float3(1.3888888,1.3850416,1.3513514),float3(2,2,2.3));
    t1 = saturate(t1+float3(.1,.1,1)*ads_stop_profile(d1,1,.2));
    float3 t2 = ads_stop_profile(d2,float3(.56497175,.5714286,.5813953),4);
    return t1*t2;
}

void ads_direct_stops(inout AdsLens o, float2 uv, float2 eye, float dz, float distanceToGlass, float aa, float2 extra)
{
    float opening = saturate(pip_ads_meta.y);
    float axial = abs(dz)/(dz < 0 ? .032 : .048);
    float seat = opening*(1-smoothstep(.72,1.03,axial));
    // Project the relative displacement to a 101.6 mm reference relief.
    // 10.5 mm sets the scale of the field model, not a threshold on raw XY.
    float zoomGain = ads_pupil_gain(pip_ads_stage.z);
    float gain = (.1016/max(distanceToGlass,.005))*(zoomGain/.0105);
    float2 displacement = (eye+extra)*gain;
    float2 q = 2*(uv-.5);
    float r = length(q);
    float extent = length(displacement);
    const float field = .29;
    const float travel = .55;
    const float exitRadius = .59;
    const float pupilRadius = .285;
    float rim = 1-smoothstep(.985-aa,1.005+aa,r);
    float stopRadius = lerp(.08,1.02,opening)/(1+.58*axial);
    float stopDistance = length(q-travel*displacement);
    float edge = .013+aa;
    float stop = 1-smoothstep(stopRadius-edge,stopRadius+edge,stopDistance);
    o.opticalEye = float3(eye,dz);
    // Only angular travel engages the new profiles. Cross-fade over
    // the existing fully illuminated central eye box, before it clips.
    float turn = min(extent,pip_ads_pupil_extra.w*gain);
    float weight = smoothstep(0,exitRadius-pupilRadius,turn)*smoothstep(.32,.94,abs(pip_ads_eye.w));
    o.transmission = 0;
    if (weight < 1)
        o.transmission = ads_overlap(length(displacement+field*q),exitRadius,pupilRadius)*(seat*stop*rim);
    [branch] if (weight > 0)
    {
        // Convert OGSR's angular excursion to the measured reference
        // ocular (15 mm radius at 84.26 mm). Mesh size must not change
        // preset sensitivity. The socket distance uses the unzoomed eye.
        // Use the neutral depth here. The axial error enters sourceEye.z once.
        float scale = (ads_source_radius/.015)*(.08426/max(distanceToGlass-dz,.005));
        float3 sourceEye = float3(-(eye+extra)*scale,-.04286755-dz*scale);
        float cm = 100*length(sourceEye-float3(0,.0144,0));
        float nearGain = lerp(1,exp2(.3),saturate((15-cm)/15));
        float farGain = lerp(exp2(-5.),1,saturate((300-cm)/150));
        float2 lever = .05*nearGain*farGain*float2(15,35)-.025;
        sourceEye.xy *= zoomGain;
        float3 pupil = ads_turn_pupil(uv-.5,sourceEye,lever);
        // The unzoomed tube lives in ads_rays. Reference attenuates
        // radiance before the 1/2.2 transfer. OGSR already applied that
        // transfer in ads_transmitted, so convert the multiplier once.
        float tunnel = 1-smoothstep(stopRadius-edge,stopRadius+edge,r);
        o.transmission = lerp(o.transmission,pow(pupil,1./2.2)*(seat*tunnel*rim),weight);
        o.ink = lerp(1,dot(pupil,1./3.),weight);
    }
}

AdsLens ads_lens(float2 uv, float2 pixel, float3 viewPos, float2 a, float2 b, float det, bool optical, float zoomFactor)
{
    AdsLens o;
    o.valid = optical && abs(pip_ads_eye.w) > .0001 && abs(det) > 1e-14;
    o.pupil = o.valid && pip_ads_eye.w > 0;
    o.mark = uv;
    o.screen = .5;
    o.transmission = 1;
    o.ink = 1;
    o.opticalEye = 0;
    // Do not magnify the image a second time. This value shapes the exit pupil
    // in the legacy mode. Dispersion is determined by the lens, not the zoom detent.
    o.magnification = saturate((max(pip_ads_meta.w,zoomFactor)-1.0)/7.0);
    float3 dx = ddx(viewPos), dy = ddy(viewPos);
    // On a tilted plane UV is rational in screen position. UV/Z is affine.
    // Its zero crosses at the projected centre for every pixel on the plane.
    float invZ = rcp(max(.001,viewPos.z));
    float2 weighted = (uv-.5)*invZ;
    float2 ax = ddx(weighted), ay = ddy(weighted);
    float projectDet = ax.x*ay.y-ay.x*ax.y;
    float3 ray = float3(viewPos.xy,1)*invZ;
    float3 rayX = ddx(ray), rayY = ddy(ray);
    if (!o.valid) return o;

    float2 fromCentre = lg_pixels(uv-.5,a,b,det);
    if (viewPos.z > .001 && abs(projectDet) > 1e-14)
        fromCentre = lg_pixels(weighted,ax,ay,projectDet);
    float2 centre = (pixel-fromCentre)*screen_res.zw;
    float2 control = .5+pip_ads_axis.xy;
    float seating = smoothstep(.32,.94,abs(pip_ads_eye.w));
    // The projected control ray and its captured texel must coincide. Only
    // the approach uses the mesh centre. Preserve the legacy opt-out path.
    bool direct = pip_ads_stage.y > 1.5;
    float2 target = control + (o.pupil && !direct ? pip_ads_stage.zw : float2(0,0));
    o.screen = lerp(centre,target,(o.pupil ? 1.0 : .62)*seating);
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
    [branch] if (direct)
    {
        // Both XY/Z and 1/Z are affine in screen pixels. Evaluate them at
        // the centre of the actual ocular, then project its forward point
        // through the same HUD projection. Works for tilted and mirrored UVs.
        float3 c = ray-rayX*fromCentre.x-rayY*fromCentre.y;
        float rayDet = rayX.x*rayY.y-rayY.x*rayX.y;
        float3 origin = float3(c.xy,1)/max(c.z,.001);
        float depth = dot(origin,N);
        bool geometry = viewPos.z > .001 && c.z > .001 && depth > .001 &&
            abs(projectDet) > 1e-14 && abs(rayDet) > 1e-14 && dot(N,N) > .9;
        float front = pip_ads_stage.w;
        bool fittedPlane = pip_ads_objective.w > .5 && pip_ads_track.w > .0001;
        if (fittedPlane)
            o.screen = pip_ads_objective.xy;
        else if (geometry && front > .001)
        {
            float3 objective = origin+front*N;
            float2 slope = objective.xy/max(objective.z,.001)-c.xy;
            o.screen = centre+lg_pixels(slope,rayX.xy,rayY.xy,rayDet)*screen_res.zw;
        }
        else
            o.screen = control;
        // Project a displacement in glass radii onto the actual disc. Both
        // (uv-.5)/z and 1/z are affine in screen pixels, even on a tilted mesh.
        // Screen directions keep a mirrored UV set from reversing the step.
        float2 stride = pip_ads_motion.yz;
        float reach = length(stride);
        if (reach > .00001)
        {
            float2 dir = stride/reach;
            float amount = .5*min(reach,.95);
            float slopeUV = length(ax*dir.x+ay*dir.y);
            float deltaInvZ = rayX.z*dir.x+rayY.z*dir.y;
            float denom = slopeUV-amount*deltaInvZ;
            float pixels = geometry && denom > 1e-10 ? amount*c.z/denom :
                amount/max(length(a*dir.x+b*dir.y),1e-7);
            o.screen += dir*pixels*screen_res.zw;
        }
        delta = pixel-o.screen*screen_res.xy;
        o.mark = .5+a*delta.x+b*delta.y;
        bool tracked = pip_ads_track.w > .0001;
        float2 localEye = tracked ? pip_ads_track.xy : -off;
        float dzDirect = tracked ? pip_ads_track.z : relief;
        float aaDirect = clamp(2*(length(a)+length(b)),.003,.045);
        float distanceToGlass = fittedPlane ? pip_ads_objective.z : (geometry ? depth : .08425+dzDirect);
        float2 extra = float2(dot(pip_ads_pupil_extra.xy,U.xy),dot(pip_ads_pupil_extra.xy,V.xy));
        ads_direct_stops(o,uv,localEye,dzDirect,distanceToGlass,aaDirect,extra);
        return o;
    }
    float2 residual = a*(pixel.x-fromCentre.x-control.x*screen_res.x)
                    + b*(pixel.y-fromCentre.y-control.y*screen_res.y);
    // The fitted mesh already includes the pose, the recoil animation and the
    // displayed eye. Use the HUD estimate only if an unambiguous fit is unavailable.
    bool fitted = pip_ads_track.w > .0001;
    float R = fitted ? clamp(pip_ads_track.w,.007,.018) : .011;
    float2 decentre = fitted ? pip_ads_track.xy/R : -off/R-.42*residual;
    // Increase sensitivity close to the axis without multiplying a large
    // displacement a second time. This radial mapping stays monotonic.
    decentre *= 1+1.80*exp(-10.8*dot(decentre,decentre));
    float dz = fitted ? pip_ads_track.z : relief;
    // Separate axial eye relief, lateral pupil clipping and the two stops.
    // Normalize by the on-axis overlap at each point of the field.
    float axial = abs(dz)/(dz < 0 ? .032 : .048);
    float opening = saturate(pip_ads_meta.y);
    float2 q = 2*(uv-.5);
    float r = length(q);
    float mag = o.magnification;
    float eyeR = .338;
    float exitR = lerp(.81,.59,mag)*(1-.29*saturate(axial));
    float fieldRadius = (exitR-.5*eyeR)*.86;
    float2 field = q*fieldRadius;
    float aligned = ads_overlap(length(field),exitR,eyeR);
    float separation = length(field-decentre);
    o.opticalEye = float3(fitted ? pip_ads_track.xy : -off,dz);
    float pupil = ads_overlap(separation,exitR,eyeR);
    pupil = saturate(pupil/max(aligned,.001));
    float gate = (1-smoothstep(.72,1.03,axial))*(1-smoothstep(.96,1.39,length(decentre)));
    float2 farQ = q-(.64+.13*saturate(axial))*decentre;
    float2 nearQ = q+.14*decentre;
    float farR = lerp(.08,1.08,opening)/(1+.58*axial);
    float farD = length(farQ), nearD = length(nearQ);
    float aa = clamp(2*(length(a)+length(b)),.003,.045);
    float feather = .19*smoothstep(0,.5,length(decentre));
    float farStop = 1-smoothstep(farR-.052-aa-feather,farR+.012+aa+feather,farD);
    float nearStop = 1-smoothstep(.964-aa,1.002+aa,nearD);
    float barrel = 1-smoothstep(.985-aa,1.005+aa,r);
    o.transmission = pupil*(nearStop*farStop*barrel*gate*opening);

    return o;
}

// The physical PiP raster starts at (0,0) in a possibly larger scope target.
// Convert only once. Clamp to valid texel centres, including the last row/column.
float2 ads_source_uv(float2 tc)
{
    float4 window = pip_ads_capture.x > 0 ? pip_ads_capture : float4(.5,.5,1,1);
    float2 inset = .5*screen_res.zw*window.zw;
    return clamp(window.xy+(tc-.5)*window.zw,inset,2*window.xy-inset);
}

float3 ads_sample(float2 tc)
{
#ifdef PIP_LENS_CLAMP_H
    return s_prev_frame.SampleLevel(smp_rtlinear,pip_sample_uv(ads_source_uv(tc)),0).rgb;
#else
    return pip_prev_sample0(ads_source_uv(tc)).rgb;
#endif
}

struct AdsImage
{
    float3 scene;
    float2 primary;
    float2 dispersed;
};

// Signed adjustment to the source sampling radius. Centre and rim are fixed.
// The start radius gates only the edge term, independently of fisheye.
float ads_extra_warp(float r2)
{
    float radius = clamp(pip_ads_warp.z,0,.95);
    float start2 = radius*radius;
    float t = saturate((r2-start2)/(1-start2));
    float edge = pow(t,clamp(pip_ads_warp.w,1,8));
    return dot(clamp(pip_ads_warp.xy,-.2,.2),float2(r2,edge));
}

// Coordinates are in the eye lens chart, radius .5. The view and both
// optical paths are evaluated here before the mesh-to-PiP change of basis.
struct AdsRays
{
    float2 directOffset, colourOffset, captureVector;
    float3 transmission;
    float scatter;
};

float ads_skirt(float radius, float inverseRadius, float slope)
{
    float d = max(0,1-radius*inverseRadius)*slope;
    return exp(-d*d);
}

AdsRays ads_rays(float2 p, float3 eye)
{
    AdsRays rays;
    float2 view = ads_source_view(float3(2*ads_source_radius*p,-.04286755)-float3(eye.xy,-eye.z));
    float r = length(p);
    float2 footprint = (p-27.475*view)*.033333-.0000005;
    float rho = length(footprint);
    float2 bend = footprint*ads_skirt(rho,2,3.25);
    float2 edge = (p-.575*view)*pow(smoothstep(.38,.5,r),3.5);
    float2 extra = p*((1-saturate(4*r*r))*ads_extra_warp(saturate(4*r*r)));
    rays.directOffset = extra-.2*(bend+edge);
    rays.colourOffset = rays.directOffset-.04*edge;
    rays.captureVector = footprint;
    rays.transmission = 1-float3(ads_skirt(rho,2.5,40),ads_skirt(rho,2.5,50),ads_skirt(rho,2.487562,100));

    float cm = 100*length(eye-float3(0,.0144,.04286755));
    float nearGain = lerp(1,exp2(.3),saturate((15-cm)/15));
    float farGain = lerp(exp2(-5.),1,saturate((300-cm)/150));
    float stop = 3.0003*length(p+(.75*nearGain*farGain-.025)*view);
    rays.scatter = saturate(ads_skirt(stop,1.428571,6)+ads_skirt(r,2.173913,15)-ads_skirt(r,2.083333,20));
    return rays;
}

float2 ads_to_scene(float2 offset, float scale, float2 a, float2 b, float det)
{
    return lg_pixels(offset,a,b,det)*scale*screen_res.zw;
}

static const float3 ads_luma = float3(.212639,.715169,.072192);

// The second optical path is a luminance-weighted, elliptical footprint.
// Trace it directly in the native scene rather than building a reduced mip.
// Paired, fixed taps in capture space. No frame noise, no texture reads
// from the bezel or the reticle. The dispersion and rim reuse their taps.
static const float2 ads_focus_disk[16] = {
    float2(0.1767767,0.0000000),
    float2(-0.2257722,0.2068258),
    float2(0.0345581,-0.3937712),
    float2(0.2845712,0.3711728),
    float2(-0.5222232,-0.0923739),
    float2(0.4946954,-0.3146847),
    float2(-0.1654659,0.6155250),
    float2(-0.3155615,-0.6075944),
    float2(0.6846422,0.2500302),
    float2(-0.7122561,0.2940090),
    float2(0.3433545,-0.7337286),
    float2(0.2537302,0.8089320),
    float2(-0.7647459,-0.4431859),
    float2(0.8971340,-0.1972324),
    float2(-0.5475069,0.7787722),
    float2(-0.1264868,-0.9760897)
};

float2 ads_focus_tap(int i, float2 radius)
{
    return radius*ads_focus_disk[i >> 1]*((i & 1) == 0 ? 1.0 : -1.0);
}

float3 ads_focus_sample(float2 tc, float2 radius)
{
    float3 sum = 0;
    [branch] if (radius.y > 0)
    {
        [loop] for (int i=0; i<16; ++i)
        {
            float2 tap = radius*ads_focus_disk[i];
            sum += ads_sample(tc+tap);
            sum += ads_sample(tc-tap);
        }
        sum *= 1./32.;
    }
    else
        sum = ads_sample(tc);
    return sum;
}

float3 ads_dispersion(float2 tc, float2 chart, float scale, float2 a, float2 b, float det, float2 radius)
{
    float r = length(chart);
    float weight = smoothstep(.15,.5,r);
    float3 result = 0;
    [branch] if (weight > 0)
    {
        float2 u = chart/max(r,.00001);
        float2 radial = ads_to_scene(.002*weight*u,scale,a,b,det);
        float2 lateral = ads_to_scene(.010*weight*float2(-u.y,u.x),scale,a,b,det);
        float4 sum = 0;
        // Match the flat field at the start of dispersion even on HDR edges.
        float bias = lerp(1.,smoothstep(0,.01,weight),smoothstep(0,.15,radius.y*screen_res.y));
        [loop] for (int i=0; i<32; ++i)
        {
            float n = i+.5;
            float s,c;
            sincos(n*2.39996323,s,c);
            float2 tap = tc+sqrt(n/32.)*(radial*c+lateral*s);
            float3 rgb = max(0,ads_sample(tap+ads_focus_tap(i,radius)));
            sum += float4(rgb,1)*(1+bias*min(dot(rgb,ads_luma)*.25,8.));
        }
        result = sum.rgb/max(sum.a,1.);
    }
    else
        result = ads_focus_sample(tc,radius);
    return result;
}

// The input in OGSR has already been tone mapped. Evaluate the screen blend
// in light space. The mean transmittance of the outer annulus replaces the
// reference material map. No fixed-colour ring or reflection of the player.
float3 ads_transmitted(float3 image, float3 scattered, float r, float3 throughput)
{
    // Neutral transmission in the post-tonemap signal. Keep the spectral
    // cut-off and local light on the inner rim out of the flat central field.
    float3 direct = pow(pip_scope_transmission()*max(image,0),2.2)*throughput;
    float rim = smoothstep(.30,.46,r)*ads_skirt(r,2,2.25);
    float light = dot(pow(max(scattered,0),2.2),ads_luma);
    float3 veil = pow(max(.4*light*throughput,0),.75);
    float3 halo = 4*rim*float3(.00076,.00165,.00195)*veil;
    return pow(max(0,direct+(1-saturate(direct))*saturate(halo)),1./2.2);
}

AdsImage ads_visible_image(AdsLens lens, float2 uv, float2 tc, float scale, float2 a, float2 b, float det)
{
    AdsImage o = (AdsImage)0;
    float2 p = uv-.5;
    float3 eye = lens.opticalEye*(.019236916/(pip_ads_track.w > .0001 ? pip_ads_track.w : .012));
    AdsRays rays = ads_rays(p,eye);
    // Reference the distortion to the projected mark. Even with a displaced
    // eye and moving glass both rays still sample the aim point there.
    AdsRays anchor = ads_rays(uv-lens.mark,eye);
    float master = saturate(pip_ads_motion.x);
    float2 primary = (rays.directOffset-anchor.directOffset)*master;
    float2 second = (rays.colourOffset-anchor.colourOffset)*master;
    o.primary = tc+ads_to_scene(primary,scale,a,b,det);
    o.dispersed = tc+ads_to_scene(second,scale,a,b,det);
    // Fade the last subpixel tail uniformly across the glass. Once the
    // radius is negligible the direct path goes back to one texture read.
    float pixels = clamp(pip_ads_motion.w,0,8)*screen_res.y/1080.;
    pixels *= smoothstep(.015,.10,pixels);
    float2 radius = pixels*scale*screen_res.zw;
    float3 direct = ads_focus_sample(o.primary,radius);
    float3 split = direct;
    [branch] if (length(p+second) > .15 || any(primary != second))
        split = ads_dispersion(o.dispersed,p+second,scale,a,b,det,radius);
    float3 scattered = split;
    [branch] if (length(primary-second) > .000001)
        scattered = ads_dispersion(o.primary,p+primary,scale,a,b,det,radius);

    // Loss of radial focus only in the narrow band between the two stops.
    float rho = length(rays.captureVector);
    float radial = saturate(ads_skirt(rho,2.564103,20)-ads_skirt(rho,2.5,40));
    [branch] if (radial > .00001)
    {
        float2 delta = ads_to_scene(.000977*rays.captureVector/max(rho,.00001),scale,a,b,det);
        float3 sum = 0, colour = 0;
        [loop] for (int j=-15; j<15; ++j)
        {
            float2 tap = j*delta+ads_focus_tap(j+15,radius);
            sum += ads_sample(o.primary+tap);
            colour += ads_sample(o.dispersed+tap);
        }
        direct = lerp(direct,sum/30.,radial);
        split = lerp(split,colour/30.,radial);
    }
    float3 image = lerp(lerp(direct,split,float3(.1,0,1)),scattered,rays.scatter);
    o.scene = ads_transmitted(image,scattered,length(p),rays.transmission);
    if (pip_ads_stage.y > 1.5) o.scene *= lens.transmission;
    return o;
}

AdsImage ads_image(AdsLens lens, float2 uv, float2 tc, float scale, float2 a, float2 b, float det)
{
    AdsImage result = (AdsImage)0;
    [branch] if (any(lens.transmission >= .00001))
        result = ads_visible_image(lens,uv,tc,scale,a,b,det);
    return result;
}

float3 ads_compose(AdsLens lens, AdsImage optics, float3 field)
{
    if (pip_ads_stage.y > 1.5) return any(lens.transmission >= .00001) ? field : 0;
    return field*lens.transmission;
}
#endif
