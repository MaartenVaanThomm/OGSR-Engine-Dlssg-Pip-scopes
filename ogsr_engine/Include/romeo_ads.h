#pragma once

#include <algorithm>
#include <cmath>

// Niezalezny stan animacji jednego przedmiotu HUD. Sekundy, metry, radiany.
// Nie odczytuje poprzednich sprezyn ani stanu renderera.
namespace romeoads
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
inline float Follow(float a, float b, float dt, float tau)
{
    return Mix(a, b, 1.f - std::exp(-dt / tau));
}

struct Input
{
    float horizontal{}, vertical{}, strafe{}, forward{};
};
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
inline Layer Gesture(bool enter, float u)
{
    const float rise = Crest(u, 0.f, .33f, .78f);
    const float tail = Crest(u, .76f, .87f, 1.f);
    if (!enter)
    {
        const float side = Crest(u, 0.f, .28f, .79f);
        const float drop = Crest(u, 0.f, .55f, 1.f);
        return {.008f*side, -.038f*drop, .010f*rise, -.003f*rise, .012f*drop, .036f*side};
    }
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
    float side{}, up{}, lean{}, gait{}, speed{};
    // Osobne obwiednie. Nowe zdarzenie nie zeruje niedokonczonego powrotu.
    struct Wave { float age{}, pose{}, field{}; };
    Wave waves[8]{};
    unsigned int nextWave{};
    float coverage{};
    Frame from{}, frame{};
    Layer reaction{};

    void Begin(bool enter, float rotate, float rate)
    {
        from = frame;
        aiming = enter;
        active = true;
        elapsed = 0.f;
        weight = enter ? 1.f - from.size : from.size;
        // Podobnie jak skrypt M620 czas zalezy od czasu przejscia modelu.
        // Zakres ogranicza roznice miedzy zestawami danych OGSR i Romeo.
        duration = (enter ? (std::clamp)(rotate * 2.f, .69f, .84f) :
                            (std::clamp)(rotate / .70f, .48f, .60f)) * (std::clamp)(rate, .3f, 3.f);
    }

    void Pulse(float strength, float motionScale = 1.f)
    {
        if (!active || !aiming || !(strength > 0.f))
            return;
        const float field = (std::min)(strength, 1.6f);
        waves[nextWave] = {0.f, (std::clamp)(field * motionScale, 0.f, 1.5f), field};
        nextWave = (nextWave + 1u) % 8u;
    }

    void UpdateWaves(float dt, float gain)
    {
        float body = 0.f, cover = 0.f;
        for (auto& wave : waves)
        {
            if (wave.field <= 0.f)
                continue;
            wave.age += dt;
            const float t = wave.age;
            const float peak = Crest(t, 0.f, .046f, .145f);
            const float rebound = Crest(t, .12f, .174f, .245f);
            body += wave.pose * (peak - .19f * rebound);
            // Krotkie zasloniecie i slabszy slad, ktory sumuje sie przy kolejnych impulsach.
            cover += wave.field * (.64f * Crest(t, 0.f, .043f, .135f) +
                                     .32f * Crest(t, 0.f, .065f, .32f));
            if (t >= .32f)
                wave = {};
        }
        coverage = Unit(gain * cover);
        const float k = gain * (std::clamp)(body, -.32f, 1.32f);
        reaction = {.0018f*k, -.0105f*k, -.017f*k, 0.f, -.014f*k, .010f*k};
    }

    void Step(bool enter, float dt, float rotate, float rate, const Input& input)
    {
        if (!active && !enter)
            return;
        if (aiming != enter)
            Begin(enter, rotate, rate);
        if (dt <= 0.f)
            return;
        elapsed += dt;
        const float u = Unit(elapsed / duration);
        const float target = enter ? 1.f : 0.f;
        frame.lateral = Mix(from.lateral, target, Ease(0.f, enter ? .34f : .68f, u));
        frame.vertical = Mix(from.vertical, target, Ease(.01f, enter ? .48f : .68f, u));
        frame.depth = Mix(from.depth, target, Ease(0.f, enter ? .345f : .64f, u));
        const float k = enter ? .81f*Ease(0.f,.36f,u) + .19f*Ease(.45f,.92f,u) : Ease(0.f,.66f,u);
        frame.size = Mix(from.size, target, k);
        const float opening = enter ? Ease(.17f*weight, .17f*weight+.30f, u) : Ease(0.f, .205f, u);
        frame.visible = Mix(from.visible, target, opening);

        // Bezwladnosc w widoku: niezalezne osie, neutralny cel bez obrotu.
        side = Follow(side, std::tanh(input.horizontal * 4.1f), dt, .052f);
        up = Follow(up, std::tanh(input.vertical * 4.3f), dt, .058f);
        lean = Follow(lean, std::tanh(input.strafe * .7f), dt, .14f);
        speed = Follow(speed, Unit(std::hypot(input.strafe,input.forward) * .58f), dt, .09f);
        gait = std::fmod(gait + dt*speed*8.8f, 6.2831853f);
        const float walk = speed * std::sin(gait);
        const float lift = speed * std::sin(2.f*gait);
        const float gain = frame.size;
        const Layer dynamicPose{-.014f*side - .003f*lean + .0022f*walk, .0115f*up + .0023f*lift,
            .004f*side - .003f*up, .017f*side - .008f*lean, -.011f*up, -.058f*side + .030f*lean};
        Layer motion = Blend({}, Gesture(enter,u), weight);
        const Layer drift = Blend({}, dynamicPose, gain);
        motion.x += drift.x;
        motion.y += drift.y;
        motion.z += drift.z;
        motion.yaw += drift.yaw;
        motion.pitch += drift.pitch;
        motion.roll += drift.roll;
        frame.pose = Blend(from.pose, motion, Ease(0.f,.065f,u));
        frame.camera = Blend(from.camera, Blend({}, Camera(enter ? elapsed : elapsed * .80f / duration), weight), Ease(0.f,.045f,elapsed));

        UpdateWaves(dt, gain);
        if (!enter && u >= 1.f)
            *this = Controller{};
    }

    bool ModelActive() const { return active && (aiming || elapsed < duration); }
};
} // namespace romeoads
