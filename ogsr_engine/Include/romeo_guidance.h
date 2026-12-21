#pragma once

#include "romeo_hands.h"

namespace romeohands
{
// Odpowiedz lokalna profilu Romeo, osobny stan na kazde wejscie w PiP.
struct Guidance
{
    float horizontal{}, vertical{}, stepSide{}, panSide{}, average{};

    static float Recenter(float v, float amount)
    {
        return std::copysign((std::max)(0.f,std::fabs(v)-amount),v);
    }

    static float Track(float history, float speed, float dt)
    {
        // Przeciwna predkosc najpierw kasuje poprzednie wychylenie.
        const float input = dt*speed*(history*speed < 0.f ? 2.f : 1.f);
        const float decayed = (std::clamp)(history+input,-1.f,1.f)*(1.f-5.f*dt);
        if (speed != 0.f)
            return decayed;
        return Recenter(decayed, (.3f+std::fabs(decayed))*.375f*dt);
    }

    void Step(float dt, float yawSpeed, float pitchSpeed, int side)
    {
        if (!(dt > 0.f))
            return;
        dt = (std::min)(dt,.05f);
        average = average > 0.f ? average + .2f*(dt-average) : dt;
        horizontal = Track(horizontal,yawSpeed,average);
        vertical = Track(vertical,pitchSpeed,average);

        const float advance = average/.35f;
        if (side == 0)
            stepSide = Recenter(stepSide,advance*(.1f+2.f*std::fabs(stepSide)));
        else
        {
            const float direction = side > 0 ? 1.f : -1.f;
            const float rate = stepSide*direction < 0.f ? 3.f : 1.f;
            stepSide = (std::clamp)(stepSide+direction*advance*rate,-1.f,1.f);
        }
        // Dla ustawien Romeo prog rozpoczecia obrotu i prog podtrzymania sa rozne.
        if (std::fabs(yawSpeed) > (panSide == 0.f ? 7.f : 0.f))
            panSide = (std::clamp)(panSide-.75f*yawSpeed*average,-.9f,.9f);
        else
            panSide = Recenter(panSide,advance);
    }

    float X() const { return .015f*horizontal; }
    float Y() const { return -(vertical > 0.f ? .010f : .005f)*vertical; }
    float Bank() const { return (std::clamp)(stepSide+panSide,-1.f,1.f); }
};

struct ArmMount
{
    Vec right{.15f,-.14f,-.10f}, left{-.15f,-.14f,-.10f};
    int source{};

    bool Valid() const
    {
        const float span = (right-left).Size();
        return source && span > .045f && span < .85f && right.Size() < .9f && left.Size() < .9f;
    }
};

// Kazdy bark ma osobny, ruchomy punkt spoczynku. Pierwsza probka
// po wejsciu w ADS lub po zmianie szkieletu nie wprowadza przesuniecia.
struct Shoulders
{
    ArmMount rest{};
    Vec right{}, left{};

    void Step(float dt, const ArmMount& sample)
    {
        if (!sample.Valid() || rest.source != sample.source ||
            (sample.right-rest.right).Size() > .3f || (sample.left-rest.left).Size() > .3f)
        {
            rest = sample.Valid() ? sample : ArmMount{};
            right = left = {};
            return;
        }
        if (!(dt > 0.f))
            return;
        const float k = 1.f-std::exp(-dt/.105f);
        rest.right = rest.right+(sample.right-rest.right)*k;
        rest.left = rest.left+(sample.left-rest.left)*k;
        right = (sample.right-rest.right)*.18f;
        left = (sample.left-rest.left)*.18f;
    }
};

// Ruch spoczynkowy trwa rowniez w marszu. Przy aktywnej warstwie
// ruchu OGSR nie dodajemy kolejnego cyklu krokow.
struct Layers
{
    float walk{}, idle{}, stride{}, phase{};
    Vec travel{}, rotation{}, idleRotation{};

    void Step(float dt, bool moving, bool nativeWalk)
    {
        if (!(dt > 0.f))
            return;
        const float tau = 6.28318531f;
        idle = (std::min)(1.f,idle+dt/.4f);
        phase = std::fmod(phase+dt*tau/8.f,tau);
        walk = nativeWalk ? 0.f : (std::clamp)(walk+(moving ? dt : -dt)/.4f,0.f,1.f);
        stride = walk > 0.f ? std::fmod(stride+dt*tau*(24.f/23.f),tau) : 0.f;
        const float s = std::sin(stride), c = 1.f-std::cos(stride);
        const float k = walk;
        travel = Vec{-.0011f*s,-.00145f*c-.0007f*(1.f-std::cos(2.f*stride)),-.00088f*s}*k;
        idleRotation = Vec{.00042f*std::cos(2.f*phase+2.3f),.00027f*std::cos(phase-1.2f),
                        .00058f*std::cos(2.f*phase-1.f)}*idle;
        rotation = idleRotation + Vec{.0036f*s,.0007f*s,-.006f*c}*k;
    }
};
} // namespace romeohands
