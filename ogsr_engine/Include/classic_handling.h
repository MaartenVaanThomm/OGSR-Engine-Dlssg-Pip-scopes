#pragma once
#include <algorithm>
#include <cmath>
#include "pip_ads_rig.h"

namespace pipads
{
struct Handling
{
    float hip{}, iron{}, scope{}, canted{};
    float Total() const { return Ordinary() + scope; }
    float Ordinary() const { return hip + iron + canted; }
};

inline Handling BlendHandling(bool useHip, bool useIron, bool useScope, float zoom, float cant = 0.f)
{
    const float t = (std::clamp)(zoom,0.f,1.f);
    const float a = t*t*(3.f-2.f*t);
    const float side = (1.f-a)*(std::clamp)(cant,0.f,1.f);
    return {useHip ? 1.f-a-side : 0.f, useIron && !useScope ? a : 0.f, useScope ? a : 0.f, side};
}

inline float HudRayRatio(float worldDegrees, float hudFov)
{
    const float hudDegrees = hudFov <= 1.f ? worldDegrees*hudFov : hudFov;
    if (!(worldDegrees>0.f && worldDegrees<180.f && hudDegrees>0.f && hudDegrees<180.f))
        return 1.f;
    constexpr float halfRad = .00872664625997f;
    return std::tan(halfRad*hudDegrees)/std::tan(halfRad*worldDegrees);
}

inline float RayCorrection(float ratio, float depth, float scope)
{
    return ratio > .001f && depth > 0.f ? depth*(1.f/ratio-1.f)*(1.f-scope) : 0.f;
}

// Only the visual transform borrows part of an abrupt mouse delta. A steady input
// quickly releases the remainder, so the model never trails by a whole frame.
struct HipFilter
{
    float previous{}, held{};
    float Step(float delta, float dt)
    {
        if (!(dt > .00001f && dt <= .1f) || !std::isfinite(delta))
        {
            previous = held = 0.f;
            return 0.f;
        }
        const float speed = delta/dt;
        const float jump = (std::clamp)((std::abs(speed-previous)-.15f)/1.5f,0.f,1.f);
        previous = speed;
        const float keep = std::exp(-dt/.009f);
        held = (std::clamp)(keep*held + (.08f+.56f*jump)*delta*(.009f/dt)*(1.f-keep),-.025f,.025f);
        return held;
    }
};

inline float CantDispersion(float hip, float aimed)
{
    return hip + .60f*(aimed-hip);
}

// Aim owns press and release. The alternate key only switches an existing aim.
struct Cant
{
    bool preferred{}, active{};
    float phase{};
    bool CanSwitch(bool zoomed) const { return zoomed || active; }
    void Begin() { preferred = active = true; }
    void End() { active = false; }
    void Release(bool alternate, bool toggle)
    {
        if (!toggle && !alternate) End();
    }
    void Normal() { preferred = false; End(); }
    void Holster() { End(); phase = 0.f; }
    void Step(float seconds, float duration)
    {
        const float delta = seconds/(duration > .001f ? duration : .25f);
        phase = (std::clamp)(phase + (active ? delta : -delta),0.f,1.f);
    }
    float Blend() const { return phase*phase*(3.f-2.f*phase); }
};

// Per-item follow and transition motion. This never participates in input
// ownership, so residual oscillation after raising cannot eat a fire press.
struct Carry
{
    float heading{}, pitch{}, sprint{}, remaining{};
    bool following{}, lowered{};
    Axis yaw{}, lift{}, roll{};
    unsigned seed{0x71293u};

    float Variation()
    {
        // Independent of the simulation RNG and of the number of rendered frames.
        seed = seed*1664525u+1013904223u;
        return .76f+.48f*float(seed >> 16)/65535.f;
    }

    void Step(bool down, bool running, float eyeH, float eyeP, float dt)
    {
        if (!(dt > 0.f)) return;
        if (dt > .1f)
        {
            *this = {};
            lowered = down;
            sprint = running ? 1.f : 0.f;
            dt = .1f;
        }
        const float target = running ? 1.f : 0.f;
        sprint += (std::clamp)(target-sprint,-9.f*dt,9.f*dt);
        // Keep the gun below the line of sight even when looking up at rest.
        const float chest = eyeP*(eyeP > 0.f ? .22f : .58f);
        const float lag = std::remainder(heading-eyeH,6.2831853f);
        heading = eyeH+(following ? (std::clamp)(lag*std::exp(-9.f*dt),-.42f,.42f) : 0.f);
        pitch = chest+(following ? (pitch-chest)*std::exp(-10.f*dt) : 0.f);
        following = true;
        if (down != lowered)
        {
            lowered = down;
            const float direction = down ? 1.f : -1.f;
            yaw.v += direction*.92f*Variation();
            lift.v += direction*.78f*Variation();
            roll.v -= direction*2.35f*Variation();
            remaining = 1.f;
        }
        yaw.Advance(0.f,20.f,.38f,dt);
        lift.Advance(0.f,22.f,.40f,dt);
        roll.Advance(0.f,27.f,.32f,dt);
        remaining = (std::max)(0.f,remaining-dt);
    }

    void Rest()
    {
        const unsigned next = seed;
        *this = {};
        seed = next;
    }
};

struct LowReady
{
    Carry carry{};
    bool requested{};
    float phase{};
    bool Active() const { return requested || phase > 0.f; }
    void Holster(bool remember)
    {
        carry.Rest();
        requested = remember && requested;
        phase = 0.f;
    }
    void Toggle(bool allowed)
    {
        if (requested || allowed) requested = !requested;
    }
    bool RaiseForFire()
    {
        const bool consumed = Active();
        requested = false;
        return consumed;
    }
    float Step(bool allowed, float seconds, float duration)
    {
        if (!allowed) requested = false;
        const float target = requested ? 1.f : 0.f;
        const float response = (std::clamp)(2.5f*seconds/(duration > .001f ? duration : .3f),0.f,1.f);
        phase += response*(target-phase);
        if (std::abs(target-phase) < .01f) phase = target;
        return phase;
    }
};
}
