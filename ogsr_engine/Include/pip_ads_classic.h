#pragma once
#include "pip_ads_rig.h"
#include "pip_ads_follow.h"
#include "pip_ads_stride.h"

#include "pip_ads_profile.h"

namespace pipads
{
// The forward direction has no mouse-dependent hinge. Apply the bank
// shared with the eye once, then add only the measured relative wrist roll.
inline pipdlssg::StockFrame ClassicFrame(const Pose& p, float amount, float roll, float headRoll)
{
    const pipdlssg::StockPoint travel{p.x*amount,p.y*amount,p.z*amount};
    return pipdlssg::StockArc({},{0.f,0.f,1.f},travel,p.yaw*amount,p.pitch*amount,
                              -headRoll+(p.roll+p.stockRoll)*amount*roll);
}

struct ClassicRig
{
    FollowView eye{};
    Stride gait{};
    Body body{};
    Axis wrist{}, armSide{}, armLift{}, torsoYaw{}, torsoPitch{};
    Axis kick{}, rise{}, rock{};
    float walk{};

    static float Throw(float speed, float full)
    {
        const float u = 1.5f*speed/full;
        const float fourth = u*u*u*u;
        return u/std::pow(1.f+fourth*fourth,.125f);
    }

    Pose Update(const Input& in, float dt, float heading, float pitch, float walkGain)
    {
        eye.Update(heading,pitch,dt);
        if (!in.body)
        {
            gait = {};
            body = {};
        }
        else
            gait.Update(in.right,in.forward,in.grounded && !in.ladder,in.crouch,in.footfall,dt);
        walk = in.body ? (std::clamp)(walkGain,0.f,2.f) : 0.f;

        // Only mouse events can excite the wrist. The head follows the
        // actual direction, including changes between input events.
        constexpr float rad = .01745329252f;
        const float u = in.mouseDriven ? Throw(in.horizontal,420.f*rad) : 0.f;
        const float v = in.mouseDriven ? Throw(in.vertical,320.f*rad) : 0.f;
        const float load = std::sqrt((std::clamp)(in.kg,1.4f,8.f)/3.5f);
        const float tension = (.6f+.4f*Unit(in.stamina))/std::sqrt(load);
        const float drive = in.guided ? in.inertia : 0.f;
        // X-Ray bank and a positive rotation of the right axis towards up
        // have opposite signs. The wrist never drives the bore in yaw/pitch.
        wrist.Advance(8.4f*rad*u,6.21f*tension,1.f,dt);
        armSide.Advance(8.4f*rad*u,6.2831853f*tension,1.f,dt);
        armLift.Advance(5.4f*rad*v,6.2831853f*tension,1.f,dt);
        const float yawError = std::remainder(heading-eye.heading,6.2831853f);
        torsoYaw.Advance(.31f*Bound(yawError,.48f),12.94f,.8f,dt);
        torsoPitch.Advance(.31f*Bound(eye.pitch-pitch,.38f),12.94f,.8f,dt);

        // Independent, event-driven channels. No gait contact or braking
        // impulse is injected into the recoil or mouse paths.
        const float impulse = (std::clamp)(in.impulse,0.f,3.f)/load;
        if (dt > 0.f && impulse > 0.f)
        {
            kick.v = (std::max)(kick.v-1.10f*impulse,-2.4f);
            rise.v = (std::max)(rise.v-1.85f*impulse,-4.f);
            rock.v = (std::min)(rock.v+.75f*impulse,2.f);
        }
        kick.Advance(0.f,26.f*tension,.67f,dt);
        rise.Advance(0.f,24.f*tension,.61f,dt);
        rock.Advance(0.f,19.f*tension,.70f,dt);
        if (in.body)
        {
            body.Begin(in,dt,load);
            body.Step(in,load,tension,dt,0.f,0.f);
        }
        const float bob = body.heave.x+body.compression.x;
        const float lean = body.lean.x;
        Pose p{};
        // The large shared excursion is applied outside PoseAmount, equally
        // to both endpoints, even if the player scales the hand animation.
        p.strideSide = walk*(gait.x-gait.eyeX);
        p.strideLift = walk*(gait.y-gait.eyeY);
        p.x = walk*(gait.x-gait.sharedX)+lean;
        p.y = walk*(gait.y-gait.sharedY)+.17f*kick.x+bob;
        p.z = walk*(gait.z-gait.sharedZ)+Bound(kick.x,.04f)+.31f*bob;
        p.eyeX = walk*(gait.eyeX-gait.sharedX)+.19f*lean;
        p.eyeY = walk*(gait.eyeY-gait.sharedY)+.21f*bob;
        p.yaw = walk*gait.yaw-.70f*lean;
        p.pitch = walk*gait.pitch+Bound(rise.x,.068f)-1.65f*bob;
        p.roll = walk*gait.roll+Bound(rock.x,.052f)+body.rock.x;
        p.twist = drive*torsoYaw.x;
        p.cant = .52f*body.rock.x;
        p.shoulderX = .60f*lean+.10f*p.twist;
        p.shoulderY = .56f*bob+.10f*drive*torsoPitch.x;
        p.shoulderZ = .22f*kick.x;
        p.elbow = .21f*drive*armLift.x;
        p.brace = .16f*drive*armSide.x-.8f*bob;
        p.stockRoll = drive*wrist.x;
        return p;
    }
};
} // namespace pipads
