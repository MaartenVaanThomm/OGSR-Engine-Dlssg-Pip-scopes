#pragma once

#include "pip_dlssg_math.h"

namespace romeohands
{
// Tor obrotu z pelnego ADS scope-axis. Wejscie z tego samego filtra
// kamery co w bazie, bez dodatkowego opozniania kamery i bez rozniczkowania.
struct PanSettings
{
    float mass{1.f}, stiffness{1.2f}, damping{.85f}, scale{.75f};
    float roll{1.f}, push{1.f}, pitchPush{1.f}, lead{1.f};
};

struct PanSpring
{
    float x{}, v{};
    void Step(float target, float omega, float zeta, float dt)
    {
        float a, b;
        pipdlssg::AnalyticDampedSpringStep(x,v,target,omega,zeta,dt,a,b);
        x = a;
        v = b;
    }
};

struct PanMotion
{
    PanSpring yaw{}, pitch{}, bank{}, depth{};
    float heading{}, elevation{}, roll{}, z{};

    void Step(float dt, float horizontal, float vertical, const PanSettings& p)
    {
        if (!(dt > 0.f))
            return;
        constexpr float rad = .01745329252f;
        const float k = p.stiffness/std::sqrt(p.mass);
        const float bankDamp = (std::clamp)(p.damping*(.58f/.62f),.30f,1.35f);
        const float posDamp = (std::clamp)(p.damping*(.68f/.62f),.30f,1.35f);
        // Poprzedni kat napedza Z. Przechyl ma wlasna predkosc i wraca wolniej.
        const float targetZ = pipdlssg::AdsPushZ(yaw.x,pitch.x,p.push,p.pitchPush);
        yaw.Step(p.lead*p.mass*5.6f*rad*std::tanh(horizontal*.036f/(5.6f*rad)),16.5f*k,p.damping,dt);
        pitch.Step(p.lead*p.mass*4.2f*rad*std::tanh(vertical*.030f/(4.2f*rad)),16.5f*k,p.damping,dt);
        bank.Step(-p.mass*p.roll*11.5f*rad*std::tanh(horizontal*.088f/(11.5f*rad)),10.8f*k,bankDamp,dt);
        depth.Step(targetZ,15.f*k,posDamp,dt);
        heading = (std::clamp)(yaw.x*.60f*p.scale,-5.2f*rad,5.2f*rad);
        elevation = (std::clamp)(pitch.x*.60f*p.scale,-4.8f*rad,4.8f*rad);
        roll = (std::clamp)(bank.x*.88f*p.scale,-13.6f*rad,13.6f*rad);
        z = (std::clamp)(depth.x*.76f*p.scale,-.028f,.024f);
    }
};
} // namespace romeohands
