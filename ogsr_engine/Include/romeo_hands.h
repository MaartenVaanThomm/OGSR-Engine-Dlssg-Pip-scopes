#pragma once

#include <algorithm>
#include <cmath>

// Dynamika animacji HUD. Pozycje w bazie ramion, jednostki silnika i sekundy.
// Dwa punkty podparcia w aktualnej pozie HUD i jedna sztywna transformacja.
namespace romeohands
{
struct Vec
{
    float x{}, y{}, z{};
    Vec operator+(Vec b) const { return {x+b.x, y+b.y, z+b.z}; }
    Vec operator-(Vec b) const { return {x-b.x, y-b.y, z-b.z}; }
    Vec operator*(float f) const { return {x*f, y*f, z*f}; }
    float Dot(Vec b) const { return x*b.x + y*b.y + z*b.z; }
    Vec Cross(Vec b) const { return {y*b.z-z*b.y, z*b.x-x*b.z, x*b.y-y*b.x}; }
    float Size() const { return std::sqrt(Dot(*this)); }
    Vec Limit(float radius) const
    {
        const float n = Size();
        return n > radius ? (*this)*(radius/n) : *this;
    }
};

// Wektor obrotu daje jedna ortogonalna transformacje, bez skalowania obu ramion.
inline Vec Rotate(Vec r, Vec v)
{
    const float a = r.Size();
    const float s = a < .001f ? 1.f-a*a/6.f : std::sin(a)/a;
    const float c = a < .001f ? .5f-a*a/24.f : (1.f-std::cos(a))/(a*a);
    const Vec u = r.Cross(v);
    return v + u*s + r.Cross(u)*c;
}

struct Grip
{
    Vec right, left;
    bool paired{};
    Vec Centre() const { return paired ? right + (left-right)*.42f : right; }
};

struct Pose
{
    Vec pivot, travel, angle;
    Vec Place(Vec point) const { return pivot + travel + Rotate(angle, point-pivot); }
};

// Dokladny krok tlumienia krytycznego przy stalym wymuszeniu w tej klatce.
struct Spring
{
    Vec value{}, velocity{};
    void Step(float dt, float omega, Vec goal)
    {
        const Vec offset = value-goal;
        const Vec rate = velocity+offset*omega;
        const float decay = std::exp(-omega*dt);
        value = goal+(offset+rate*dt)*decay;
        velocity = (velocity-rate*(omega*dt))*decay;
    }
};

struct Drive
{
    Vec right{}, left{}; // niezalezne przemieszczenia barkow
    float yawRate{}, pitchRate{}, mass{3.5f};
    Vec pulse{}, twist{};
};

struct Rig
{
    Spring linear{}, angular{};

    // Ruch wspolny obu punktow przesuwa srodek. Roznica poprzeczna
    // obraca model wokol srodka chwytu. Skladowa wzdluz osi nie rozciaga rak.
    void Step(float dt, const Grip& grip, const Drive& in)
    {
        if (!(dt > 0.f))
            return;
        const Vec bar = grip.left-grip.right;
        const float span = bar.Size();
        const bool pair = grip.paired && span > .04f;
        const float load = std::sqrt((std::clamp)(in.mass,1.5f,7.f)/3.5f);
        Vec centre = in.right, torque{};
        if (pair)
        {
            centre = in.right+(in.left-in.right)*.42f;
            torque = bar.Cross(in.left-in.right)*(1.f/(span*span));
        }

        // Predkosc pierwszej kamery wprowadza przeciwne odchylenia w obu
        // punktach. Uklad nadal reaguje przy nieruchomym szkielecie aktora.
        // Miekka kompresja dotyczy tylko animacji. Nie ogranicza ruchu widoku.
        const Vec sweep{in.yawRate,-in.pitchRate,0.f};
        const Vec axis = pair ? bar*(1.f/span) : Vec{0.f,0.f,1.f};
        const float lever = pair ? (std::clamp)(span,.16f,.45f) : .27f;
        torque = torque + axis.Cross(sweep)*(-.014f*load/lever);
        const Vec turn = torque*(1.f/std::sqrt(1.f+torque.Dot(torque)/(.080f*.080f)));
        const Vec shift = centre*(1.f/std::sqrt(1.f+centre.Dot(centre)/(.018f*.018f)));
        linear.Step(dt,52.f/load,shift+in.pulse);
        angular.Step(dt,42.f/load,turn+in.twist);
    }

    Pose Result(const Grip& grip, float amount) const
    {
        return {grip.Centre(),linear.value*amount,angular.value*amount};
    }
};
} // namespace romeohands
