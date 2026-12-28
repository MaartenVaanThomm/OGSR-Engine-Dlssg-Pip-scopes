#pragma once
#include "pip_ads_rig.h"

namespace pipads
{
// Coordinates in the fitted ocular frame, in metres. The emitter is stationary in
// that frame. Movement of the grip already appears in the measured centre.
struct LensSample
{
    float u{}, v{}, depth{};
};

// A short interruption in fitting the disc must not turn a displaced pose
// into the next neutral. Bounds in both frames and milliseconds reject stalls.
struct FitHistory
{
    unsigned frame{}, tick{};
    float owner{}, session{};
    LensSample offset{};
    bool Recent(unsigned now, unsigned ms, float id, float generation, bool reacquiring) const
    {
        if (generation == 0.f || generation != session || id != owner || now < frame || ms < tick)
            return false;
        return now-frame <= (reacquiring ? 4u : 3u) && ms-tick <= (reacquiring ? 90u : 65u);
    }

    // Only the carried eye changes during a gap. Do not feed the prediction
    // back to the filter or advance the timestamp of the last real measurement.
    LensSample Predict(LensSample delta) const
    {
        return {offset.u-delta.u,offset.v-delta.v,offset.depth+delta.depth};
    }
};

struct PupilTracker
{
    LensSample zero{};
    bool seated{};
    float x{}, y{}, vx{}, vy{};
    bool direct{};

    // The packet contains the neutral eye carried by the current weapon,
    // expressed relative to the displayed eye. In the fitted ocular frame the
    // latter is therefore at -carried.xy. Positive Z increases eye relief.
    // The neutral is reconstructed every draw for diagnostics only. A first
    // sample during motion, pause or reacquisition must preserve the offset.
    LensSample Direct(LensSample measured, LensSample carried, float phase, bool settled)
    {
        direct = true;
        seated = settled && phase >= .999f;
        zero = {measured.u-carried.u, measured.v-carried.v, measured.depth-carried.depth};
        x = y = vx = vy = 0.f;
        return {-carried.u, -carried.v, carried.depth};
    }

    // The eye can recenter a few mm during a sustained turn. A flick is too fast
    // to follow. The state belongs to this sight only and never feeds the camera.
    LensSample Update(LensSample measured, LensSample carried, float phase, float dt, bool settled = true)
    {
        if (direct) *this = PupilTracker{};
        const LensSample neutral{measured.u-carried.u,measured.v-carried.v,measured.depth-carried.depth};
        if (dt > 0.f && !seated && settled && phase >= .999f)
        {
            zero = neutral;
            seated = true;
        }
        else if (seated && settled && phase >= .999f && std::abs(carried.depth) < .004f &&
                 carried.u*carried.u+carried.v*carried.v < .000016f)
        {
            const float k = -std::expm1(-2.f*Unit(dt));
            zero.u += k*(neutral.u-zero.u);
            zero.v += k*(neutral.v-zero.v);
            zero.depth += k*(neutral.depth-zero.depth);
        }

        // At first approach the seated relief is unknown. Use the measured axis
        // near the start, then remove the authored static offset as the stock seats.
        // A reversal must not reapply the previous neutral to a moving mount.
        const bool fixed = seated && settled;
        const float capture = Ease((phase-.30f)/.50f);
        const float du = fixed ? measured.u-zero.u :
            carried.u+(1.f-capture)*Bound(neutral.u,.020f);
        const float dv = fixed ? measured.v-zero.v :
            carried.v+(1.f-capture)*Bound(neutral.v,.020f);
        const float depth = fixed ? measured.depth-zero.depth :
            carried.depth+.018f*(1.f-MountPose(phase));
        const float len = std::sqrt(du*du+dv*dv);
        const float fraction = (.29f*capture)*(std::min)(1.f,.011f/(std::max)(len,.00001f));
        float left = (std::clamp)(dt,0.f,.1f);
        while (left > 0.f)
        {
            const float t = (std::min)(left,1.f/240.f);
            left -= t;
            const float ax = 625.f*(du*fraction-x)-50.f*vx;
            const float ay = 625.f*(dv*fraction-y)-50.f*vy;
            const float accel = std::sqrt(ax*ax+ay*ay);
            const float k = t*(std::min)(1.f,.85f/(std::max)(accel,.00001f));
            vx += ax*k;
            vy += ay*k;
            x += vx*t;
            y += vy*t;
        }
        return {x-du,y-dv,depth};
    }
};
} // namespace pipads
