#pragma once

#include <algorithm>
#include <cmath>

namespace romeohands
{
// Odtworzenie zachowania ADS z X-Ray Monolith w ukladzie HUD OGSR.
// Zrodla i parametry profilu opisano w docs/migracja/11_RUCH_RAK_ADS.md.
// Osobny stan na przedmiot, zeby przejscie z innego widoku nie oddawalo jego ruchu.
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
} // namespace romeohands
