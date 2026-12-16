#pragma once

#include <algorithm>
#include <cmath>

// Dynamika animacji HUD. Pozycje w bazie widoku, jednostki silnika i sekundy.
// Dwie tlumione sprezyny lacza sztywna poze z animowanymi nadgarstkami.
// Ruch widoku zmienia uklad odniesienia, nie jest zadanym przesunieciem modelu.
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

struct Drive
{
    Vec supportDelta{};
    Vec cameraDelta{};  // poprzedni widok w nowej bazie, przyrost kata od poprzedniej klatki
    float mass{3.5f}, strafe{}, forward{};
    bool crouch{}, nativeWalk{};
    Vec pulse{}, twist{};
};

struct Rig
{
    Vec pos{}, vel{}, rotation{}, angular{};
    float stride{}, phase{}, walking{}, lean{};

    void Step(float dt, const Grip& grip, const Drive& in)
    {
        if (!(dt > 0.f))
            return;
        dt = (std::min)(.05f, dt);
        const float m = (std::clamp)(in.mass, 1.5f, 7.f);
        const Vec centre = grip.Centre();
        const Vec bar = grip.paired ? grip.left-grip.right : Vec{};
        const float length = bar.Size();
        const Vec axis = length > .04f ? bar*(1.f/length) : Vec{0.f,0.f,1.f};
        const Vec a = bar*(-.42f), b = bar*.58f;
        const float axial = m*.007f, transverse = axial + m*.244f*length*length;
        const Vec base = (in.cameraDelta*(1.f/dt)).Limit(2.6f);
        const Vec carry = base.Cross(centre.Limit(.65f))*.23f - (in.supportDelta*(.38f/dt)).Limit(.26f);
        const Vec turn = base*.78f;
        const float speed = (std::min)(1.f, std::hypot(in.strafe,in.forward)*.60f);
        const int steps = (std::max)(1, static_cast<int>(std::ceil(dt*360.f)));
        const float h = dt/static_cast<float>(steps);

        for (int j=0; j<steps; ++j)
        {
            // M455 i M631: pochylenie w bok, krok w ADS oraz bardzo maly ruch katowy
            // w spoczynku. Nie dubluj dzialajacej warstwy ruchu z danych OGSR.
            phase = std::fmod(phase+h*.78539816f, 6.28318531f);
            stride = std::fmod(stride+h*speed*6.55637f, 6.28318531f);
            walking += ((in.nativeWalk ? 0.f : speed)-walking)*(1.f-std::exp(-h/.11f));
            lean += ((std::clamp)(in.strafe*.65f,-1.f,1.f)-lean)*(1.f-std::exp(-h/.115f));
            const float gait = walking*(in.crouch ? .70f : 1.f);
            const float rest = (1.f-speed)*(in.nativeWalk ? 0.f : 1.f);
            const float sway = std::sin(stride), step = std::sin(stride*2.f);
            const Vec target = in.pulse + Vec{.0011f*sway*gait, -.0017f*(1.f-std::cos(stride))*gait+.0023f*std::fabs(lean),
                                             -.00085f*step*gait};
            const Vec tilt = in.twist + Vec{.00066f*rest*std::sin(phase*2.f) + .0021f*step*gait,
                .00047f*rest*std::sin(phase) - .0087f*lean + .001f*sway*gait,
                .00072f*rest*std::sin(phase*3.f) - .0305f*lean + .0062f*(1.f-std::cos(stride))*gait};

            // Predkosc wzgledem poruszajacej sie bazy. Sily w dloniach dzialaja na
            // wspolny srodek i jednoczesnie wytwarzaja moment wzgledem niego.
            const Vec dv = vel + carry*.74f;
            const Vec dw = angular + turn*.72f;
            const Vec ra = Rotate(rotation,a), rb = Rotate(rotation,b);
            const Vec fa = (target - pos + (Rotate(tilt,a)-ra))*3950.f - (dv+dw.Cross(ra))*151.f;
            const Vec fb = (target - pos + (Rotate(tilt,b)-rb))*2780.f - (dv+dw.Cross(rb))*112.f;
            const Vec torque = ra.Cross(fa) + rb.Cross(fb) + (tilt-rotation)*23.f - dw*1.25f;
            const Vec parallel = axis*axis.Dot(torque);
            const Vec accel = parallel*(1.f/axial) + (torque-parallel)*(1.f/transverse);
            vel = (vel + (fa+fb)*(h/m)).Limit(.90f);
            angular = (angular + accel*h).Limit(4.f);
            pos = (pos+(vel+carry)*h).Limit(.024f);
            rotation = (rotation+(angular+turn)*h).Limit(.072f);
        }
    }

    Pose Result(const Grip& grip, float amount) const
    {
        return {grip.Centre(), pos*amount, rotation*amount};
    }
};
} // namespace romeohands
