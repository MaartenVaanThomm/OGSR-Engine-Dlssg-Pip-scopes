#pragma once

#include "pip_dlssg_math.h"

namespace romeohands
{
// Tor obrotu z pelnego ADS scope-axis. Wejscie z tego samego filtra
// kamery co w bazie, bez dodatkowego opozniania kamery i bez rozniczkowania.
inline constexpr float DefaultTurnStiffness = 1.12f;
inline constexpr float DefaultRollStiffness = 1.40f;

struct PanSettings
{
    float mass{1.f}, stiffness{1.2f}, damping{.85f}, scale{.75f};
    float amplitude{1.f};
    bool triggerPivot{};
    float turnStiffness{DefaultTurnStiffness}, rollStiffness{DefaultRollStiffness};
    bool mouseX{}, mouseY{};
    float returnSpeed{1.35f}, rebound{.12f};
    float roll{1.f}, push{1.f}, pitchPush{1.f}, lead{1.f};
};

struct PanSpring
{
    float x{}, v{};
    bool armed{};
    void Step(float target, float omega, float zeta, float dt)
    {
        float a, b;
        pipdlssg::AnalyticDampedSpringStep(x,v,target,omega,zeta,dt,a,b);
        if (!std::isfinite(a) || !std::isfinite(b))
        {
            x = v = 0.f;
            return;
        }
        x = a;
        v = b;
    }

    // Ta sama sprezyna i predkosc po zakonczeniu ruchu myszy.
    // Dla swobodnego powrotu ze spoczynku rebound to stosunek pierwszego
    // przeciwnego wychylenia do poczatkowego. Kolejne spada jak jego kwadrat.
    void Aim(float target, float omega, float dt, bool mouse, const PanSettings& p)
    {
        if (!p.triggerPivot || !(p.returnSpeed > 0.f))
            armed = false;
        else if (mouse)
            armed = true;

        if (mouse || !armed)
        {
            Step(target,omega,p.damping,dt);
            return;
        }
        const float fraction = (std::clamp)(p.rebound,0.f,.25f);
        const float decay = -std::log((std::max)(fraction,1e-6f));
        const float damping = fraction > 0.f ? decay/std::sqrt(decay*decay+9.8696044f) : 1.f;
        Step(target,omega*p.returnSpeed,damping,dt);
        if (std::fabs(target)<1e-6f && std::fabs(x)<1e-6f && std::fabs(v)<1e-5f)
            armed = false;
    }
};

// Przesuniecie c = p - R*p zachowuje punkt p przy dowolnym obrocie R.
// Osie i punkt musza nalezec do tego samego ukladu wspolrzednych HUD.
template <class Matrix, class Point>
inline void AnchorPan(Matrix& rotation, const Point& pivot)
{
    Point rotated;
    rotation.transform_dir(rotated,pivot);
    rotation.c.set(pivot).sub(rotated);
}

// Os Z przechodzaca przez punkt lufy. Przechyl nakladamy w lokalnym
// ukladzie modelu przed obrotem w poziomie i pionie, jak w #392.
template <class Matrix, class Point>
inline void ApplyBoreRoll(Matrix& turn, const Point& axis, float angle)
{
    if (angle == 0.f)
        return;
    Matrix bank;
    bank.rotateZ(angle);
    AnchorPan(bank,axis);
    turn.mulB_43(bank);
}

struct PanMotion
{
    bool enabled{true};
    bool triggerPivot{};
    PanSpring yaw{}, pitch{}, bank{}, depth{};
    float heading{}, elevation{}, roll{}, z{};

    void SetEnabled(bool on)
    {
        if (on != enabled)
        {
            // Takze przy zmianie na pauzie nie zachowuj energii poprzedniego ruchu.
            *this = PanMotion{};
            enabled = on;
        }
    }

    void Step(float dt, float horizontal, float vertical, const PanSettings& p)
    {
        if (!enabled)
            return;
        triggerPivot = p.triggerPivot;
        // Poziom i pion wokol spustu, przechyl osobno wokol osi lufy.
        // Zachowaj starsze ustawienia w wariancie bez punktu na spuscie.
        const float turnK = triggerPivot ? p.turnStiffness : 1.f;
        const float rollK = triggerPivot ? p.rollStiffness : 1.f;
        if (triggerPivot)
        {
            depth = PanSpring{};
            z = 0.f;
        }
        if (rollK <= 0.f)
        {
            bank = PanSpring{};
            roll = 0.f;
        }
        if (!(dt > 0.f))
            return;
        constexpr float rad = .01745329252f;
        const float k = p.stiffness/std::sqrt(p.mass);
        // Pelne ADS scope-axis: skala przed sprezynami i AdsPushZ.
        const float amp = p.amplitude*p.mass;
        const auto limit = [](float input, float bound) {
            return bound <= 1e-5f ? 0.f : bound*std::tanh(input/bound);
        };
        const float bankDamp = (std::clamp)(p.damping*(.58f/.62f),.30f,1.35f);
        const float posDamp = (std::clamp)(p.damping*(.68f/.62f),.30f,1.35f);
        // Poprzedni kat napedza Z. Przechyl ma wlasna predkosc i wraca wolniej.
        const float targetZ = pipdlssg::AdsPushZ(yaw.x,pitch.x,p.push,p.pitchPush);
        const float turnOmega = 16.5f*k*turnK;
        yaw.Aim(p.lead*limit(horizontal*.036f*amp,5.6f*rad*amp),turnOmega,dt,p.mouseX,p);
        pitch.Aim(p.lead*limit(vertical*.030f*amp,4.2f*rad*amp),turnOmega,dt,p.mouseY,p);
        if (rollK > 0.f)
            bank.Step(-limit(horizontal*.088f*(amp*p.roll),11.5f*rad*(amp*p.roll)),10.8f*k*rollK,bankDamp,dt);
        if (!triggerPivot)
            depth.Step(targetZ,15.f*k,posDamp,dt);
        heading = (std::clamp)(yaw.x*.60f*p.scale,-5.2f*rad,5.2f*rad);
        elevation = (std::clamp)(pitch.x*.60f*p.scale,-4.8f*rad,4.8f*rad);
        roll = (std::clamp)(bank.x*.88f*p.scale,-13.6f*rad,13.6f*rad);
        z = (std::clamp)(depth.x*.76f*p.scale,-.028f,.024f);
    }
};
} // namespace romeohands
