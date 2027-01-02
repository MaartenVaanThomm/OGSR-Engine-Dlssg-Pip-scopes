#pragma once
#include <algorithm>
#include <cmath>

// Visual trajectory from feature/romeo-ads-optics e9323ea. Independent of
// the gameplay zoom ramp, per-weapon, evaluated once per displayed frame.
namespace pipmount
{
inline float Unit(float v) { return (std::clamp)(v, 0.f, 1.f); }
inline float Ease(float a, float b, float v)
{
    const float t = Unit((v - a) / (b - a));
    return t * t * (3.f - 2.f * t);
}
inline float Crest(float t, float a, float b, float c)
{
    return Ease(a, b, t) * (1.f - Ease(b, c, t));
}
inline float Mix(float a, float b, float t) { return a + (b - a) * t; }
struct Layer
{
    float x{}, y{}, z{}, yaw{}, pitch{}, roll{};
};
struct Frame
{
    float lateral{}, vertical{}, depth{}, size{}, visible{};
    Layer pose{}, camera{};
};

inline Layer Blend(const Layer& a, const Layer& b, float u)
{
    return {Mix(a.x,b.x,u), Mix(a.y,b.y,u), Mix(a.z,b.z,u),
            Mix(a.yaw,b.yaw,u), Mix(a.pitch,b.pitch,u), Mix(a.roll,b.roll,u)};
}

// Ruch dodatkowy z wlasnym zwrotem i dojsciem do spoczynku. Nie jest kopia pliku animacji.
// Najpierw model przecina kadr nisko, dopiero potem wznosi sie i zbliza.
inline Layer Gesture(float u)
{
    const float rise = Crest(u, 0.f, .33f, .78f);
    const float tail = Crest(u, .76f, .87f, 1.f);
    const float cross = Crest(u, 0.f, .265f, .79f);
    const float low = Crest(u, 0.f, .17f, .52f);
    return {-.009f*cross + .0007f*tail, -.026f*low + .0034f*rise - .0028f*tail,
            .045f*rise - .0045f*tail, -.013f*rise + .0013f*tail, -.005f*rise, -.022f*rise};
}

inline Layer Camera(float t)
{
    const float a = Crest(t, 0.f, .195f, .43f);
    const float b = Crest(t, .39f, .52f, .80f);
    return {0.f,0.f,0.f, -.0013f*a + .0006f*b, .0076f*a - .0014f*b,
            .0068f*Crest(t,0.f,.11f,.30f) - .0032f*Crest(t,.28f,.40f,.54f) + .0013f*Crest(t,.51f,.60f,.80f)};
}

struct Controller
{
    bool active{}, aiming{};
    float elapsed{}, duration{}, weight{};
    Frame from{}, frame{};

    void Begin(bool enter, float rotate, float rate)
    {
        from = frame;
        aiming = enter;
        active = true;
        elapsed = 0.f;
        weight = enter ? 1.f - from.size : from.size;
        duration = (enter ? (std::clamp)(rotate * 2.f, .69f, .84f) :
                            (std::clamp)(rotate / .70f, .48f, .60f)) * (std::clamp)(rate, .3f, 3.f);
    }

    bool Seated() const { return active && aiming && elapsed >= duration; }
    // Share of the way from the eye to the hip, on the curve that Step uses for the pose.
    float Lowered() const { return !active ? 1.f : aiming ? 0.f : Ease(0.f,.68f,Unit(elapsed/duration)); }

    void Step(bool enter, float dt, float rotate, float rate, float tunnelTime = 1.f)
    {
        if ((!active && !enter) || !(dt > 0.f)) return;
        if (aiming != enter) Begin(enter,rotate,rate);
        elapsed = (std::min)(elapsed+dt,(std::max)(duration,.80f));
        const float u = Unit(elapsed / duration);
        const float target = enter ? 1.f : 0.f;
        const float span = .30f*(std::clamp)(tunnelTime,.5f,2.7f);
        const float opening = enter ? Ease(.17f*weight, .17f*weight+span, u) : Ease(0.f, .205f, u);
        frame.visible = Mix(from.visible, target, opening);
        if (enter)
        {
            frame.lateral = Mix(from.lateral,1.f,Ease(0.f,.34f,u));
            frame.vertical = Mix(from.vertical,1.f,Ease(.01f,.48f,u));
            frame.depth = Mix(from.depth,1.f,Ease(0.f,.345f,u));
            frame.size = Mix(from.size,1.f,.81f*Ease(0.f,.36f,u)+.19f*Ease(.45f,.92f,u));
            frame.pose = Blend(from.pose,Blend({},Gesture(u),weight),Ease(0.f,.065f,u));
            frame.camera = Blend(from.camera,Blend({},Camera(elapsed),weight),Ease(0.f,.045f,elapsed));
        }
        else
        {
            // Jeden odcinek od aktualnej pozy do biodra, takze przy przerwanym wejsciu.
            // Zamkniecie pola pozostaje niezalezne. Bez koncowego gestu i ruchu kamery.
            const float k = 1.f-Ease(0.f,.68f,u);
            frame.lateral = from.lateral*k;
            frame.vertical = from.vertical*k;
            frame.depth = from.depth*k;
            frame.size = from.size*k;
            frame.pose = Blend({},from.pose,k);
            frame.camera = Blend({},from.camera,k);
        }

        if (!enter && u >= 1.f) *this = {};
    }
};
} // namespace pipmount
