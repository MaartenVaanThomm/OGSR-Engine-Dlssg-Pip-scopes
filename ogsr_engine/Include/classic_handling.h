#pragma once
#include <algorithm>
#include <cmath>
#include <string_view>
#include "pip_ads_rig.h"

namespace pipads
{
struct HipSettings
{
    float damping{1.f}, stiffness{1.f}, sensitivity{1.f}, strength{1.f};
};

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

inline float UnarmedSensitivity(float scale)
{
    return std::isfinite(scale) ? (std::clamp)(scale,.25f,3.f) : 1.f;
}

// Crossfade sensitivity, not mouse samples. A mid-transition reversal
// continues from the same gain without adding input latency.
struct LookMix
{
    float phase{};
    bool ready{};

    void Step(bool freeLook, float dt)
    {
        const float target = freeLook ? 1.f : 0.f;
        const float span = (std::max)(dt,0.f)/.09f;
        phase = ready ? phase+(std::clamp)(target-phase,-span,span) : target;
        ready = true;
    }

    float Weight() const { return Ease(phase); }
};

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

inline bool GrozaHud(std::string_view visual)
{
    return visual.find("wpn_groza_hud") != std::string_view::npos;
}

inline float CantArmWeight(std::string_view visual)
{
    if (GrozaHud(visual)) return 1.f;
    if (visual.find("wpn_l85_hud") != std::string_view::npos) return .90f;
    if (visual.find("wpn_svu_hud") != std::string_view::npos) return .85f;
    return 0.f;
}

// Camera-relative positions in metres. Only move a sleeve when its upper
// end approaches the visible frame. Slide down and back along the normal
// to the lower edge, fading outside the horizontal field of view.
inline pipdlssg::StockPoint SleeveShift(pipdlssg::StockPoint shoulder, float tangent, float aspect,
                                      float hip, float cantRight)
{
    const float z = (std::max)(0.f,shoulder.z);
    const float side = Ease((z*tangent*aspect+.20f-std::abs(shoulder.x))/.12f);
    const float nearWeight = Ease((shoulder.z+.08f)/.12f);
    const float overlap = (std::clamp)(shoulder.y+tangent*z+.112f,0.f,.30f);
    const float drop = Unit(hip)*side*nearWeight*overlap/(1.f+tangent*tangent);
    return {0.f,-drop-.080f*Unit(cantRight),-tangent*drop};
}

struct CantFrame
{
    float x, y, z;
};

// Offsets are in camera space after the cant. Match the shared HUD model,
// so uniques with a different section or scope get the same eye relief.
inline CantFrame FrameForCant(std::string_view visual, float ironZ)
{
    const auto model = [visual](std::string_view name) { return visual.find(name) != std::string_view::npos; };
    if (model("wpn_g36_hud"))
        return {-.0355f,-.0422f,ironZ+.012f};

    float z = ironZ-.048f;
    if (model("wpn_svd_hud")) z = .098f;
    else if (model("wpn_sig550_hud")) z = .060f;
    else if (model("wpn_lr300_hud")) z = -.070f;
    else if (model("wpn_l85_hud") || model("wpn_fn2000_hud") || model("wpn_pkm_hud"))
        z = ironZ; // already close to the camera with the aimed grip
    return {-.050f,-.0422f,z};
}

inline float CantDispersion(float hip, float aimed)
{
    return hip + .60f*(aimed-hip);
}

// The last part of the visible pose change drives the settling movement.
// This is stepped once per weapon, before either HUD pass.
struct AimSettle
{
    enum class Mode { Rest, Iron, Scope, Cant };
    struct Motion { float x{}, y{}, z{}, roll{}, wristLag{}; };
    Mode mode{Mode::Rest};
    Motion pending{}, impulse{};
    float lastCant{}, lastMount{}, age{1.f}, wait{}, release{};
    bool armed{};

    // HudItem blends the mounted position first, then blends that pose
    // towards the canted grip. Use the same weights on reversals.
    static float Weight(Mode target, float side, float mount)
    {
        if (target == Mode::Cant) return side;
        return (1.f-side)*(target == Mode::Rest ? 1.f-mount : mount);
    }

    void Step(Mode next, float dt, float side, float mount)
    {
        if (dt == 0.f) return;
        const float before = Weight(next,lastCant,lastMount);
        const float now = Weight(next,side,mount);
        if (!(dt > 0.f && dt <= .4f))
        {
            *this = {};
            mode = next;
            lastCant = side;
            lastMount = mount;
            return;
        }
        lastCant = side;
        lastMount = mount;
        constexpr float contact = .92f;
        if (next != mode)
        {
            const bool exchange = next != Mode::Rest && mode != Mode::Rest;
            const bool lowering = next == Mode::Rest;
            const bool cant = next == Mode::Cant || mode == Mode::Cant;
            const bool intoCant = exchange && next == Mode::Cant;
            // Cancel a pending hit on a reversal and let any live tail
            // disappear under the new motion. A tiny tap has no impact.
            if (age < .55f && release <= 0.f) release = .075f;
            armed = before < contact && (cant || next == Mode::Scope || mode == Mode::Scope);
            wait = 0.f;
            if (armed)
            {
                const float sign = next == Mode::Cant ? 1.f : -1.f;
                const float roll = exchange ? .01745f : cant ? .030f : lowering ? .023f : .035f;
                const float horizontal = lowering ? .0034f : next == Mode::Cant ? .0023f : .00135f;
                const float weight = 1.f-before;
                pending = {-sign*horizontal*weight, (lowering ? .0075f : exchange ? .0012f : .0024f)*weight,
                           (lowering ? .003f : .0017f)*weight, sign*roll*weight, intoCant ? .05f : 0.f};
                // Preserve the approved iron/scope -> cant timing and shape.
                if (intoCant) wait = .315f;
            }
            mode = next;
        }
        age = (std::min)(1.f,age+dt);
        if (release > 0.f)
        {
            release -= dt;
            if (release <= 0.f) age = 1.f;
        }
        if (!armed) return;
        if (wait > 0.f)
        {
            wait -= dt;
            if (wait > 0.f) return;
            age = -wait;
        }
        else
        {
            if (now < contact || before >= contact) return;
            // Interpolate the threshold crossing between the two HUD samples.
            age = dt*(now-contact)/(now-before);
        }
        impulse = pending;
        armed = false;
        release = 0.f;
    }

    Motion Sample() const
    {
        if (age >= .50f+impulse.wristLag) return {};
        const auto fade = [](float t) { return (std::clamp)((.5f-t)*10.f,0.f,1.f); };
        const float t = (std::max)(0.f,age-impulse.wristLag);
        // Ramp velocity in during the last few frames of the main stroke.
        // Lift and roll share contact. Only the original ADS -> cant is offset.
        float blend = impulse.wristLag > 0.f ? 1.f : Ease(age/.032f);
        if (release > 0.f) blend *= Ease(release/.075f);
        const float wrist = 1.65f*std::exp(-9.f*t)*std::sin(25.f*t)*fade(t)*blend;
        const float lift = 1.93f*std::exp(-8.f*age)*std::sin(15.f*age)*fade(age)*blend;
        return {impulse.x*wrist,impulse.y*lift,impulse.z*lift,impulse.roll*wrist};
    }
};

// Aim owns press and release. Outside ADS the alternate key only selects
// the mode for the next press of aim.
struct Cant
{
    AimSettle settle{};
    bool preferred{}, active{};
    float phase{};
    // Bit 7 is reserved only in the client save's one-byte addon field.
    // Decode before applying addons. Never store this flag on the server or item.
    static constexpr unsigned char savedPreference = 0x80;
    unsigned char PackAddons(unsigned char addons) const
    {
        return static_cast<unsigned char>((addons & ~savedPreference) | (preferred ? savedPreference : 0));
    }
    unsigned char RestoreAddons(unsigned char saved)
    {
        Holster();
        preferred = (saved & savedPreference) != 0;
        return static_cast<unsigned char>(saved & ~savedPreference);
    }
    bool CanSwitch(bool zoomed) const { return zoomed || active; }
    bool Preselect(bool zoomed)
    {
        if (CanSwitch(zoomed)) return false;
        preferred = !preferred;
        return true;
    }
    void Begin() { preferred = active = true; }
    void End() { active = false; }
    void Release(bool alternate, bool toggle)
    {
        if (!toggle && !alternate) End();
    }
    void Normal() { preferred = false; End(); }
    void Holster() { End(); phase = 0.f; settle = {}; }
    void Step(float seconds, float duration)
    {
        const float delta = seconds/(duration > .001f ? duration : .25f);
        phase = (std::clamp)(phase + (active ? delta : -delta),0.f,1.f);
    }
    float Blend() const { return phase*phase*(3.f-2.f*phase); }

    // Only the two weights are synchronised. Clip time and event markers
    // continue at their native rate. A reversal swaps the clip roles.
    void GripWeights(float& incoming, float& outgoing, float& falloff) const
    {
        const float aimed = Blend();
        incoming = active ? aimed : 1.f-aimed;
        outgoing = 1.f-incoming;
        // A native fade must not delete the outgoing clip before the next
        // sample near the slow end of the curve. PlayCycle resets its rate.
        falloff = (std::min)(falloff,(std::max)(.1f,4.f*outgoing));
    }
};

// These hand clips contain the same pose on every key. An idle-end timer
// would repeatedly start a new blend and invalidate the corrected skeleton.
inline bool StaticCantGrip(std::string_view alias, std::string_view clip, unsigned keys)
{
    if (alias != "anm_idle_aim" && alias != "anm_idle_aim_empty" && alias != "anm_idle_aim_jammed" &&
        alias != "anm_idle_aim_w_gl" && alias != "anm_idle_aim_empty_w_gl" && alias != "anm_idle_aim_jammed_w_gl")
        return false;
    if (keys == 10) return clip == "wpn_hand_pkm_siber_idle_aim";
    return keys == 2 && (clip == "gr_aim" || clip == "oc_gloff_aim" || clip == "owa_ak74u_aim" ||
                         clip == "owa_sick_aim" || clip == "owa_sick_gloff_aim");
}

// Per-item follow and transition motion. This never participates in input
// ownership, so residual oscillation after raising cannot eat a fire press.
struct Carry
{
    static constexpr float yawLimit = .42f;
    static constexpr int defaultTurnCushion = 60;
    float heading{}, pitch{}, sprint{}, remaining{};
    float safeHeading{}, dampedYaw{};
    bool following{}, lowered{};
    Axis yaw{}, lift{}, roll{};
    unsigned seed{0x71293u};

    float Variation()
    {
        // Independent of the simulation RNG and of the number of rendered frames.
        seed = seed*1664525u+1013904223u;
        return .76f+.48f*float(seed >> 16)/65535.f;
    }

    static float SprintWeight(float elapsed, bool entering)
    {
        const float u = Unit(elapsed);
        const float t = entering ? u : 1.f-u;
        // The beginning of a sprint clip is still close to the ordinary idle pose.
        return t*t*(2.f-t);
    }

    static float SoftYaw(float lag, float start, float limit)
    {
        // Integrate smoothstep so the slope falls from one to zero, with
        // continuous curvature at both ends of the cushioning zone.
        const float x = (std::min)(std::abs(lag),limit);
        if (x <= start) return lag;
        const float t = (x-start)/(limit-start);
        return std::copysign(x-(x-start)*t*t*(1.f-.5f*t),lag);
    }

    void Follow(float eyeH, float eyeP, float dt, int cushion = 0)
    {
        // Keep the gun below the line of sight even when looking up at rest.
        const float chest = eyeP*(eyeP > 0.f ? .22f : .58f);
        const float lag = std::remainder(heading-eyeH,6.2831853f);
        const float yawLag = following ? (std::clamp)(lag*std::exp(-9.f*dt),-yawLimit,yawLimit) : 0.f;
        heading = eyeH+yawLag;
        pitch = chest+(following ? (pitch-chest)*std::exp(-10.f*dt) : 0.f);
        following = true;

        // Tools and the next follow step always use the original heading.
        if (cushion <= 0)
        {
            safeHeading = heading;
            dampedYaw = 0.f;
            return;
        }
        // Keep small corrections direct. Ease only the outer travel over
        // time, even if a single frame crosses the entire soft limit.
        constexpr float center = .04f; // radians
        const float strength = Unit(float(cushion)*.01f);
        const float direct = SoftYaw(yawLag,center,.4f*yawLimit);
        const float target = SoftYaw(yawLag,yawLimit-strength*(yawLimit-center),yawLimit);
        dampedYaw += (target-direct-dampedYaw)*(1.f-std::exp(-15.f*dt/strength));
        safeHeading = eyeH+(direct+dampedYaw);
    }

    void Step(bool down, float sprintWeight, float eyeH, float eyeP, float dt, int cushion = 0)
    {
        if (!(dt > 0.f)) return;
        if (dt > .1f)
        {
            *this = {};
            lowered = down;
            sprint = Unit(sprintWeight);
            dt = .1f;
        }
        const float target = Unit(sprintWeight);
        sprint += (std::clamp)(target-sprint,-9.f*dt,9.f*dt);
        Follow(eyeH,eyeP,dt,cushion);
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

// Share of the remaining travel covered in one frame. Exponential, so that the pose follows the same
// curve at every frame rate. Calibrated to the approved feel: 2.5/duration per second at 60 FPS.
inline float LowReadyResponse(float seconds, float duration)
{
    if (!(seconds > 0.f)) return 0.f;
    const float frame = (std::min)(2.5f/(60.f*(duration > .001f ? duration : .3f)),.95f);
    return 1.f-std::pow(1.f-frame,60.f*seconds);
}

struct LowReady
{
    Carry carry{};
    // requested is the player's choice. suspended holds the weapon up for the attachment menu
    // without changing that choice. returning follows the menu's closing motion back down.
    bool requested{}, stowing{}, suspended{}, returning{};
    float phase{};
    float returnFrom{}, returnTo{};
    bool returnCaught{};
    bool Active() const { return requested || phase > 0.f; }
    // Drives the settling impulse too. On the way back from the menu it belongs to the catch.
    bool Wanted() const { return requested && !suspended && (!returning || returnCaught); }

    // Call once per step, before Step. progress is the closing motion's own way down, 0..1.
    void Menu(bool open, bool closing, float progress, bool caught)
    {
        if (suspended && !open && closing && requested)
        {
            returning = true;
            returnFrom = phase;
        }
        suspended = open;
        if (open || !closing || !requested) returning = false;
        returnTo = progress;
        returnCaught = caught;
    }
    // NPCs react to the selected stance immediately, even while the pose blends.
    bool LoweredForMeet(bool zoomed, bool canted) const { return (requested || stowing) && !zoomed && !canted; }
    // Hide and OnHiddenItem can both run before the first frame of the clip.
    // Keep the actual pose, even for a partly lowered or unremembered weapon.
    void BeginHide(bool remember)
    {
        stowing = phase > 0.f;
        requested = remember && requested;
    }
    void Holster(bool remember)
    {
        stowing = false;
        carry.Rest();
        requested = remember && requested;
        phase = 0.f;
    }
    void Draw(bool forceSafe)
    {
        if (!forceSafe) return;
        requested = true;
        phase = 1.f;
        carry.lowered = true;
    }
    void Toggle(bool allowed)
    {
        if (requested || allowed) requested = !requested;
    }
    // Only the press that raises the weapon is consumed. Any later press fires, also while the
    // pose is still on its way up or has gone straight into ADS.
    bool RaiseForFire()
    {
        const bool consumed = requested;
        requested = false;
        return consumed;
    }
    float Step(bool allowed, float seconds, float duration)
    {
        if (!allowed) requested = false;
        if (!requested) returning = false;
        if (returning)
        {
            phase = returnFrom+(1.f-returnFrom)*returnTo;
            return phase;
        }
        const float target = requested && !suspended ? 1.f : 0.f;
        phase += LowReadyResponse(seconds,duration)*(target-phase);
        if (std::abs(target-phase) < .01f) phase = target;
        return phase;
    }
};
}
