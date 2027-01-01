#pragma once

#include "pip_ads_follow.h"

namespace pipads
{
// The loose camera needs the entire coupled rotation and translation.
// Keep an independent history for the sight so it never inherits the
// strafe or sprint bank when the player raises the weapon.
struct CameraFollow
{
    FollowView direct{}, adjusted{};
    HeadShake shake{};
    bool tracking{};

    void CarryCamera(float h, float p, float lookH, float lookP)
    {
        direct.CarryCamera(h,p,lookH,lookP);
        if (tracking) adjusted.CarryCamera(h,p,lookH,lookP);
    }

    FollowView Update(float h, float p, float dt, float rate, float aiming, float centering,
                      const Locomotion& gait, float loose)
    {
        if (loose > 0.f && !tracking) adjusted = direct;
        direct.Update(h,p,dt,rate,aiming,centering);
        if (loose <= 0.f)
        {
            if (tracking) shake.Reset();
            tracking = false;
            return direct;
        }

        tracking = true;
        adjusted.Update(h,p,dt,rate,aiming,centering,gait);
        shake.Step(adjusted.turnRate,adjusted.liftRate,gait.speed,dt);
        if (loose >= 1.f) return adjusted;

        // Blend only the displayed pose. Retain the sight's own pupil and
        // iron offsets throughout the transition and never feed a blend back.
        auto view = direct;
        view.heading += loose*std::remainder(adjusted.heading-direct.heading,6.28318530718f);
        view.pitch += loose*(adjusted.pitch-direct.pitch);
        view.roll += loose*(adjusted.roll-direct.roll);
        view.hipX += loose*(adjusted.hipX-direct.hipX);
        view.hipY += loose*(adjusted.hipY-direct.hipY);
        return view;
    }
};
} // namespace pipads
