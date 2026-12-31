#pragma once
#include "classic_handling.h"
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

// Rendered hip motion, driven by angular input only. These axes keep their
// velocity through mouse-up and do not depend on the legacy HUD sway gate.
struct HipTurn
{
    Axis yaw{}, pitch{}, roll{};
    float horizontal{}, vertical{};

    void Step(float dx, float dy, float dt, float mass, float stiffness, float damping,
              const HipSettings& settings = {})
    {
        if (!(dt > .00001f && dt <= .1f) || !std::isfinite(dx) || !std::isfinite(dy))
        {
            *this = {};
            return;
        }
        constexpr float rad = .01745329252f;
        const float k = -std::expm1(-dt/.018f);
        horizontal += k*((std::clamp)(dx/dt,-14.f,14.f)-horizontal);
        vertical += k*((std::clamp)(dy/dt,-10.f,10.f)-vertical);
        const float speed = settings.sensitivity*std::sqrt(horizontal*horizontal + vertical*vertical);
        // Gate only the drive. A flick still rings down after the mouse stops.
        // At small speeds even an abrupt change of direction must stay quiet.
        const float trigger = Ease((speed-1.35f)/1.15f);
        const float gain = trigger*(.35f+.65f*Ease((speed-1.5f)/4.5f));
        const float frequency = std::sqrt(stiffness*settings.stiffness/mass);
        // Keep a small counterturn after a hard stop, without a second swing.
        // Heavier items take longer to move. The eye never sees this spring.
        const float settle = settings.damping*(std::clamp)(.52f+.13f*damping,.55f,.88f);
        yaw.Advance(gain*Bound(horizontal*.027f,4.2f*rad),22.f*frequency,settle,dt);
        pitch.Advance(gain*Bound(vertical*.022f,3.2f*rad),22.f*frequency,settle,dt);
        roll.Advance(-trigger*Bound(horizontal*.044f,6.4f*rad),25.f*frequency,
            settings.damping*(std::clamp)(.47f+.14f*damping,.52f,.86f),dt);
    }
};

struct ClassicRig
{
    FollowView eye{};
    Stride gait{};
    Body body{};
    Axis wrist{}, armSide{}, armLift{}, torsoYaw{}, torsoPitch{};
    float walk{};

    static float Throw(float speed, float full)
    {
        const float u = 1.5f*speed/full;
        const float fourth = u*u*u*u;
        return u/std::pow(1.f+fourth*fourth,.125f);
    }

    Pose Update(const Input& in, float dt, float heading, float pitch, float walkGain,
                bool creep = false, float aimRate = 25.f, float aiming = 1.f, float centering = 1.f)
    {
        eye.Update(heading,pitch,dt,aimRate,aiming,centering);
        return UpdatePose(in,dt,heading,pitch,walkGain,creep);
    }

    // The local actor has already stepped the eye, even on frames without an item.
    Pose UpdatePose(const Input& in, float dt, float heading, float pitch, float walkGain, bool creep)
    {
        if (!in.body)
        {
            gait = {};
            body = {};
        }
        else
            gait.Update(in.right,in.forward,in.grounded && !in.ladder,in.crouch,in.footfall,dt,creep);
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

        // Only the native actor and the authored HUD animation own recoil.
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
        p.y = walk*(gait.y-gait.sharedY)+bob;
        p.z = walk*(gait.z-gait.sharedZ)+.31f*bob;
        p.eyeX = walk*(gait.eyeX-gait.sharedX)+.19f*lean;
        p.eyeY = walk*(gait.eyeY-gait.sharedY)+.21f*bob;
        p.yaw = walk*gait.yaw-.70f*lean;
        p.pitch = walk*gait.pitch-1.65f*bob;
        p.roll = walk*gait.roll+body.rock.x;
        p.twist = drive*torsoYaw.x;
        p.cant = .52f*body.rock.x;
        p.shoulderX = .60f*lean+.10f*p.twist;
        p.shoulderY = .56f*bob+.10f*drive*torsoPitch.x;
        p.elbow = .21f*drive*armLift.x;
        p.brace = .16f*drive*armSide.x-.8f*bob;
        p.stockRoll = drive*wrist.x;
        return p;
    }
};
} // namespace pipads
