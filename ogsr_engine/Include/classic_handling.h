#pragma once
#include <algorithm>
#include <cmath>

namespace pipads
{
struct Handling
{
    float hip{}, iron{}, scope{};
    float Total() const { return hip + iron + scope; }
    float Ordinary() const { return hip + iron; }
};

inline Handling BlendHandling(bool useHip, bool useIron, bool useScope, float zoom)
{
    const float t = (std::clamp)(zoom,0.f,1.f);
    const float a = t*t*(3.f-2.f*t);
    return {useHip ? 1.f-a : 0.f, useIron && !useScope ? a : 0.f, useScope ? a : 0.f};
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

// Independent of optical zoom. Preference lives on the item, key ownership lasts one aim.
struct Cant
{
    bool preferred{}, active{}, direct{};
    float phase{};
    void Begin(bool fromKey)
    {
        preferred = active = true;
        direct = fromKey;
    }
    void End() { active = direct = false; }
    void Release(bool alternate, bool toggle)
    {
        if (!toggle && active && direct == alternate) End();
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

struct LowReady
{
    bool requested{};
    float phase{};
    bool Active() const { return requested || phase > 0.f; }
    void Holster(bool remember)
    {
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
