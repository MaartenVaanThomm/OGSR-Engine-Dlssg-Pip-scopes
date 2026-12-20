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
        return {};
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

// Czas powrotu oznacza spadek do 10% amplitudy po impulsie.
struct Defocus
{
    float value{};

    void Step(float dt, float seconds, float impulse)
    {
        if (!(dt > 0.f))
            return;
        const float k = std::exp(-2.302585093f*dt/(std::max)(.01f,seconds));
        value = (std::max)(value*k,Unit(impulse));
        if (value < .001f)
            value = 0.f;
    }
};

// Nie sumuj przeciwstawnych korekt myszy przed wykryciem ruchu.
// Ta sama informacja steruje ostroscia i wyborem fazy obu sprezyn.
struct AimInput
{
    bool horizontal{}, vertical{};
    void Record(float yaw, float pitch)
    {
        horizontal |= yaw != 0.f;
        vertical |= pitch != 0.f;
    }
    float FocusImpulse(bool walking) const { return (horizontal || vertical || walking) ? 1.f : 0.f; }
};

// Prog w stopniach zmiany kierunku w ostatnich 100 ms. Sumujemy wektor
// obrotu z myszy, bez odrzutu, ruchu kamery przy wejsciu i kolysania HUD.
// Pomiar w czasie zamiast liczby klatek. Najstarsza probke przycinamy.
struct AimFocusGate
{
    struct Sample { float dt, yaw, pitch; };
    static constexpr unsigned capacity = 128;
    Sample samples[capacity]{};
    unsigned next{}, count{};
    float degrees{}, setting{}, idle{};
    bool open{};

    float Step(float dt, float yaw, float pitch, const AimInput& input, bool walking, float threshold)
    {
        if (!(dt > 0.f))
            return 0.f;
        if (threshold != setting)
        {
            next = count = 0;
            open = false;
            degrees = idle = 0.f;
            setting = threshold;
        }
        if (!(threshold > 0.f))
            return input.FocusImpulse(walking);

        const bool changed = input.horizontal || input.vertical;
        idle = changed ? 0.f : idle+dt;
        // Nie wpuszczaj pojedynczej korekty na sile poprzedniego obrotu.
        // Toleruj rzadsze probki myszy przy wysokiej liczbie klatek.
        if (open && idle >= .016f)
        {
            next = count = 0;
            open = false;
        }
        samples[next] = {dt,yaw,pitch};
        next = (next+1u)%capacity;
        if (count < capacity)
            ++count;
        float x = 0.f, y = 0.f, remaining = .100f;
        for (unsigned i=0; i<count && remaining>0.f; ++i)
        {
            const Sample& s = samples[(next+capacity-1u-i)%capacity];
            const float part = (std::min)(1.f,remaining/s.dt);
            x += s.yaw*part;
            y += s.pitch*part;
            remaining -= s.dt;
        }
        degrees = std::hypot(x,y)*57.2957795f;
        // Nie wyzwalaj efektu przy wypadaniu starej probki z okna.
        // Mniejszy prog podtrzymania zapobiega migotaniu na granicy.
        if (open)
            open = degrees >= .6f*threshold;
        else
            open = changed && degrees >= threshold;
        return (walking || open) ? 1.f : 0.f;
    }
};

struct Controller
{
    bool active{}, aiming{};
    float elapsed{}, duration{}, weight{};
    // Osobne obwiednie. Nowe zdarzenie nie zeruje niedokonczonego powrotu.
    struct Wave { float age{}, pose{}, field{}; };
    Wave waves[8]{};
    unsigned int nextWave{};
    float coverage{}, pendingShot{};
    Defocus shot{};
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
        // Kazdy strzal daje pelny impuls ostrosci. Sile okresla g_pip_shot_blur.
        // Rozrzut i skala kopniecia wplywaja dalej na model i maske.
        pendingShot = 1.f;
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

    void Step(bool enter, float dt, float rotate, float rate, float shotTime = .22f)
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
        const float opening = enter ? Ease(.17f*weight, .17f*weight+.30f, u) : Ease(0.f, .205f, u);
        frame.visible = Mix(from.visible, target, opening);
        if (enter)
        {
            frame.lateral = Mix(from.lateral,1.f,Ease(0.f,.34f,u));
            frame.vertical = Mix(from.vertical,1.f,Ease(.01f,.48f,u));
            frame.depth = Mix(from.depth,1.f,Ease(0.f,.345f,u));
            frame.size = Mix(from.size,1.f,.81f*Ease(0.f,.36f,u)+.19f*Ease(.45f,.92f,u));
            frame.pose = Blend(from.pose,Blend({},Gesture(true,u),weight),Ease(0.f,.065f,u));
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

        shot.Step(dt,shotTime,pendingShot);
        pendingShot = 0.f;
        UpdateWaves(dt, frame.size);
        if (!enter && u >= 1.f)
            *this = Controller{};
    }

    // Koncowe dosuniecie modelu nie jest odejsciem oka od osi. W trybie
    // scope-axis nakladamy ten sam gest na punkt odniesienia, zanim do
    // widocznej pozy dojda sprezyny myszy. Przy nawrocie pozostaje czesc
    // gestu z poprzedniej klatki. Po osiagnieciu pozy nie ruszamy wzorca.
    template <class Matrix>
    void ApplyHudGesture(Matrix& visible, const Matrix& gesture, Matrix* rest, bool scopeAxis) const
    {
        visible.mulA_43(gesture);
        if (scopeAxis && rest && active && elapsed < duration)
            rest->mulA_43(gesture);
    }

    bool ModelActive() const { return active && (aiming || elapsed < duration); }
};
} // namespace romeoads
