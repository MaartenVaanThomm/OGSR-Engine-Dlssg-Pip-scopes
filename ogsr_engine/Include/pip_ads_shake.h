#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace pipads
{
// A direct exchange between two aiming poses can briefly have a nonzero
// hip animation weight. The camera never returns to hip in that interval.
inline float LooseCameraWeight(float hip, float zoom, float cant, bool zooming, bool canting)
{
    return (zooming && cant > 0.f) || (canting && zoom > 0.f) ? 0.f : hip;
}

// Movement of the actor on SlopRay's gait speeds, for the head only.
struct Locomotion
{
    float strafe{}; // -1 left, 1 right
    float speed{};  // m/s, 1.25 at the game's run speed, 3.25 in a sprint
    bool peek{};    // leaning around a corner
};

// SlopRay reads its thresholds on its own gait speeds. Map the game's run
// and sprint onto them, linear in between and proportional outside.
inline float HeadSpeed(float speed, float run, float sprint, bool crouch, bool aiming)
{
    if (!(run > .05f) || !std::isfinite(speed) || !std::isfinite(sprint)) return 0.f;
    speed = (std::max)(speed,0.f);
    const float walk = aiming ? (crouch ? .5f : 1.f) : (crouch ? 1.f : 1.25f);
    if (speed <= run || crouch || aiming || !(sprint > run+.05f)) return walk*speed/run;
    return speed <= sprint ? 1.25f+2.f*(speed-run)/(sprint-run) : 3.25f*speed/sprint;
}

// Only fast mouse turns start pulses. Locomotion must never drive or
// amplify them: CEffectorBobbing owns the rhythm of each step.
struct HeadShake
{
    float pitch{}, yaw{}, roll{};

    void Reset() { *this = HeadShake{}; }

    // Use the accepted mouse delta only. Camera effectors (including bob
    // and recoil) can rotate the view even with no mouse input.
    void AddMouse(float horizontal, float vertical)
    {
        dx += horizontal;
        dy += vertical;
    }

    // Consume every rendered frame, even when the actor scheduler skips
    // a tick. Two frames of motion must not count as one faster turn.
    void StepMouse(float dt)
    {
        const float step = 2.18166156f*(std::max)(dt,.0005f);
        Step(dx/step,dy/step,dt);
        dx = dy = 0.f;
    }

    // Look rates in units of 125 deg/s. Up to 30 pulses per second.
    void Step(float turn, float lift, float dt)
    {
        if (dt == 0.f) return;
        if (!(dt > 0.f && dt <= .4f) || !std::isfinite(turn) || !std::isfinite(lift))
        {
            Reset();
            return;
        }
        const float rate = std::abs(turn)+std::abs(lift);
        Start(rate,dt);
        float p{}, y{}, r{}; // degrees
        for (auto& pulse : pulses)
        {
            if (pulse.scale <= 0.f) continue;
            pulse.age += dt;
            if (pulse.age >= life)
            {
                pulse = {};
                continue;
            }
            const float weight = pulse.scale*(std::min)(pulse.age,life-pulse.age)/(.5f*life);
            p += weight*.3f*std::sin(pulse.tilt+.1f*pulse.age);
            y += weight*.2f*Noise(pulse.side+2.f*pulse.age);
            r += weight*.5f*Noise(pulse.bank+2.f*pulse.age);
        }
        constexpr float rad = .01745329252f;
        pitch = rad*p;
        yaw = rad*y;
        roll = rad*r;
    }

private:
    static constexpr float life = .2f;
    struct Pulse { float age{}, scale{}, tilt{}, side{}, bank{}; };
    std::array<Pulse,8> pulses{}; // at most seven overlap
    float wait{}, dx{}, dy{};
    std::uint32_t seed{0x51ed27u};

    static float Unit(float t) { return (std::clamp)(t,0.f,1.f); }

    float Phase()
    {
        seed = seed*1664525u+1013904223u;
        return 6.2831853f*float(seed >> 8)/16777216.f;
    }

    void Start(float rate, float dt)
    {
        // A sub-threshold mouse sample must not consume the next pulse.
        if (rate <= 1.f)
        {
            wait = (std::max)(0.f,wait-dt);
            return;
        }
        if (wait > 0.f && (wait -= dt) > 0.f) return;
        wait = (std::max)(0.f,wait+1.f/30.f);
        const float scale = 1.5f*Unit((rate-1.f)/3.f);
        auto* slot = &pulses[0];
        for (auto& pulse : pulses)
            if (pulse.scale <= 0.f) { slot = &pulse; break; }
            else if (pulse.age > slot->age) slot = &pulse;
        *slot = {0.f,scale,Phase(),Phase(),Phase()};
    }

    // Smooth gradient noise, about -1 to 1, period 256.
    static float Slope(int i)
    {
        std::uint32_t h = (std::uint32_t(i) & 255u)*0x9e3779b1u;
        h ^= h >> 15;
        h *= 0x85ebca77u;
        h ^= h >> 13;
        const int step = int(h & 15u)-8;
        return float(step < 0 ? step : step+1)*.125f;
    }
    static float Noise(float x)
    {
        const float cell = std::floor(x), t = x-cell;
        const float a = t*Slope(int(cell)), b = (t-1.f)*Slope(int(cell)+1);
        const float fade = t*t*t*(t*(t*6.f-15.f)+10.f);
        return 2.f*(a+(b-a)*fade);
    }
};
} // namespace pipads
