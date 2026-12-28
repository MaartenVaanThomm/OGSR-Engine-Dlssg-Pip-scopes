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
uniform float4 pip_ads_motion; // master warp, shared image and ink throw in radii, reserved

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
    float wall;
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

// A soft exit pupil and a separate, sharper field stop move in opposite
// directions. Their illuminated regions can become completely disjoint.
void ads_direct_stops(inout AdsLens o, float2 uv, float2 eye, float dz, float distanceToGlass, float aa)
{
    float opening = saturate(pip_ads_meta.y);
    float axial = abs(dz)/(dz < 0 ? .032 : .048);
    float seat = opening*(1-smoothstep(.72,1.03,axial));
    // Project the relative displacement to a 101.6 mm reference relief.
    // 10.5 mm sets the scale of the field model, not a threshold on raw XY.
    float2 displacement = eye*(.1016/max(distanceToGlass,.005))*(ads_pupil_gain(pip_ads_stage.z)/.0105);
    float2 q = 2*(uv-.5);
    float r = length(q);
    float extent = length(displacement);
    const float field = .29;
    const float travel = .55;
    const float exitRadius = .59;
    const float pupilRadius = .285;
    float separation = length(displacement+field*q);
    float spread = (.002+.008*o.magnification)*smoothstep(.42,.98,r);
    float3 light = float3(ads_overlap(max(0,separation-spread),exitRadius,pupilRadius),
                          ads_overlap(separation,exitRadius,pupilRadius),
                          ads_overlap(separation+spread,exitRadius,pupilRadius));

    float rim = 1-smoothstep(.985-aa,1.005+aa,r);
    float stopRadius = lerp(.08,1.02,opening)/(1+.58*axial);
    float stopDistance = length(q-travel*displacement);
    float edge = .013+aa;
    float stop = 1-smoothstep(stopRadius-edge,stopRadius+edge,stopDistance);
    o.transmission = light*(seat*stop*rim);

    // Keep the existing baffle grooves. Only the light admitted by both
    // stops can illuminate the tube, including during a complete blackout.
    float nearest = max(0,(1+travel*field)*extent-field*(stopRadius+edge));
    float admitted = ads_overlap(nearest,exitRadius,pupilRadius);
    float h = saturate((stopDistance-stopRadius+.045)/max(.10,1.08-stopRadius+travel*extent));
    float rings = (h+.18*h*(1-h))*6.0;
    float grooves = .70+.30*cos(6.2831853*rings)*saturate(1-fwidth(rings)*2);
    o.wall = seat*admitted*rim*(1-stop)*grooves*(.22+.78*h);
}

AdsLens ads_lens(float2 uv, float2 pixel, float3 viewPos, float2 a, float2 b, float det, bool optical, float zoomFactor)
{
    AdsLens o;
    o.valid = optical && abs(pip_ads_eye.w) > .0001 && abs(det) > 1e-14;
    o.pupil = o.valid && pip_ads_eye.w > 0;
    o.mark = uv;
    o.screen = .5;
    o.transmission = 1;
    o.wall = 0;
    // Do not magnify the image a second time. This value shapes the exit pupil
    // and spectral separation only. Keep the authored factor for digital optics.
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
        if (geometry && front > .001)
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
        ads_direct_stops(o,uv,localEye,dzDirect,geometry ? depth : .08425+dzDirect,aaDirect);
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
    float fringe = (.002+.008*mag)*smoothstep(.42,.98,r);
    float3 pupil = float3(ads_overlap(max(0,separation-fringe),exitR,eyeR),
                          ads_overlap(separation,exitR,eyeR),
                          ads_overlap(separation+fringe,exitR,eyeR));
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

    // Baffles belong to the space between the stops, not to the captured scene.
    // Their illumination is supplied below from the same sector of the PiP.
    float h = saturate((farD-farR+.045)/max(.10,1.08-farR+.52*length(decentre)));
    float rings = (h+.18*h*(1-h))*6.0;
    float grooves = .70+.30*cos(6.2831853*rings)*saturate(1-fwidth(rings)*2);
    float wallMask = max(1-farStop,1-nearStop);
    o.wall = gate*barrel*smoothstep(.07,.55,opening)*wallMask*grooves*(.22+.78*h);
    return o;
}

float3 ads_sample(float2 tc)
{
    // Use only the initialized PiP area, including at a reduced capture scale.
    return pip_prev_sample0(clamp(tc,.5*screen_res.zw,1-.5*screen_res.zw)).rgb;
}

struct AdsImage
{
    float3 scene;
    float3 wall;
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

// The middle is a registered PiP image. A continuous radial map bends the field.
// A separate path folds the scene into the lip of the lens. No history or
// screen-space colour overlay, and no sampling of the player-facing surface.
AdsImage ads_open_image(AdsLens lens, float2 uv, float2 tc, float scale, float2 a, float2 b, float det)
{
    AdsImage o = (AdsImage)0;
    float2 q = 2*(uv-.5);
    float r = saturate(length(q));
    float2 dir = q/max(length(q),.00001);
    float2 tangent = float2(-dir.y,dir.x);
    float2 radialUV = lg_pixels(.5*dir,a,b,det)*scale*screen_res.zw;
    float2 tangentUV = lg_pixels(.5*tangent,a,b,det)*scale*screen_res.zw;
    float guard = smoothstep(.009,.070,length(lens.mark-.5));
    float r2 = r*r;
    float outer = saturate((r2-.16)/.84);
    float amount = saturate(pip_ads_motion.x);
    float authored = (.14*r2+.16*outer*outer*outer)*smoothstep(.20,.56,r);
    // Sampling uses tc - bend. Preserve the sign of the extra UV adjustment.
    float bend = r*(1-r2)*(authored-ads_extra_warp(r2))*amount*guard;
    float2 principal = tc-radialUV*bend;
    float3 sharp = ads_sample(principal);
    o.scene = sharp;
    float zone = smoothstep(.36,1,r)*guard*amount;
    [branch] if (zone > .00001)
    {
        // Dispersion of the direct image and tangential field softness.
        float shift = zone*(.003+.009*lens.magnification)*(.40+.60*r2);
        float2 spread = radialUV*shift;
        float3 rgb = float3(ads_sample(principal+spread).r,sharp.g,ads_sample(principal-spread).b);
        float2 softness = tangentUV*(.009*zone);
        float3 soft = .5*(ads_sample(principal-softness)+ads_sample(principal+softness));
        o.scene = lerp(rgb,soft,.22*zone);
    }

    float fold = smoothstep(.69,.985,r)*guard*amount;
    float3 light = sharp;
    [branch] if (fold > .00001 || lens.wall > .001)
    {
        // Keep the fold in the same angular sector, even for mirrored UVs.
        // Look along the curved ring for bright colours separately from the
        // dispersed field, preserving the hue of a moving emitter.
        float knee = smoothstep(.69,1.035,r);
        float sampleR = max(.13,r-bend-.73*knee);
        float arc = (.018+.32*knee)*guard;
        float3 sum = 0, glow = 0;
        float weight = 0, brightWeight = 0;
        float width = (.006+.025*knee)*guard;
        [loop] for (int i=0;i<16;++i)
        {
            float t = (float(i)+.5)/8-1;
            float across = (frac((float(i)+.5)*.61803399)-.5)*2;
            float slope = t*arc;
            float rr = (sampleR+across*width)*rsqrt(1+slope*slope);
            float2 tap = tc+radialUV*(rr-r)+tangentUV*(rr*slope);
            float3 c = ads_sample(tap);
            float luma = max(0,dot(c,float3(.2126,.7152,.0722)));
            float energy = max(luma,.65*max(c.r,max(c.g,c.b)));
            float w = (1-.52*t*t)*(1+.25*luma);
            sum += w*c;
            weight += w;
            float bright = w*smoothstep(.32,.89,energy);
            glow += bright*c;
            brightWeight += bright;
        }
        float3 filtered = sum/max(weight,.001);
        float3 highlights = glow/max(brightWeight,.001);
        float strength = saturate(4*brightWeight/max(weight,.001));
        light = lerp(filtered,highlights,strength);
        // Keep the two chromatic rays distinct even when the light is soft.
        float2 rimTC = tc+radialUV*(sampleR-r);
        float2 split = radialUV*((.008+.015*lens.magnification)*knee);
        float3 spectral = float3(ads_sample(rimTC+split).r,ads_sample(rimTC).g,ads_sample(rimTC-split).b);
        float3 meniscus = lerp(spectral,filtered,.54);
        meniscus += max(0,light-meniscus)*(.85*strength);
        o.scene = lerp(o.scene,meniscus,fold);
    }
    o.wall = (.002+light*.093)*lens.wall;
    return o;
}

AdsImage ads_image(AdsLens lens, float2 uv, float2 tc, float scale, float2 a, float2 b, float det)
{
    AdsImage result = (AdsImage)0;
    float visible = max(lens.transmission.r,max(lens.transmission.g,lens.transmission.b))+lens.wall;
    [branch] if (visible >= .00001)
        result = ads_open_image(lens,uv,tc,scale,a,b,det);
    // The reticle is composited by each caller after ads_image. In the
    // direct path attenuate the scene here, then gate the ink separately.
    if (pip_ads_stage.y > 1.5) result.scene *= lens.transmission;
    return result;
}

float3 ads_compose(AdsLens lens, AdsImage optics, float3 field)
{
    if (pip_ads_stage.y > 1.5)
    {
        float admitted = max(lens.transmission.r,max(lens.transmission.g,lens.transmission.b));
        return optics.wall*(1-lens.transmission)+field*step(.00001,admitted);
    }
    return optics.wall*(1-lens.transmission)+field*lens.transmission;
}
#endif
