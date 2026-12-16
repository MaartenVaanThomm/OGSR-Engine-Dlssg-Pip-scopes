#pragma once

#include "romeo_hands.h"

namespace romeohands
{
// Krok boczny zachowuje reakcje profilu Romeo. Obrot widoku obsluguje WorldArms.
struct Guidance
{
    float stepSide{}, average{};

    static float Recenter(float v, float amount)
    {
        return std::copysign((std::max)(0.f,std::fabs(v)-amount),v);
    }

    void Step(float dt, int side)
    {
        if (!(dt > 0.f))
            return;
        dt = (std::min)(dt,.05f);
        average = average > 0.f ? average + .2f*(dt-average) : dt;

        const float advance = average/.35f;
        if (side == 0)
            stepSide = Recenter(stepSide,advance*(.1f+2.f*std::fabs(stepSide)));
        else
        {
            const float direction = side > 0 ? 1.f : -1.f;
            const float rate = stepSide*direction < 0.f ? 3.f : 1.f;
            stepSide = (std::clamp)(stepSide+direction*advance*rate,-1.f,1.f);
        }
    }
};

// Ortonormalna baza swiata. Wektory obrotu unikaja skoku azymutu przy +/- pi.
struct ArmAxes
{
    Vec x{1.f,0.f,0.f}, y{0.f,1.f,0.f}, z{0.f,0.f,1.f};

    Vec World(Vec v) const { return x*v.x+y*v.y+z*v.z; }
    Vec Local(Vec v) const { return {x.Dot(v),y.Dot(v),z.Dot(v)}; }
    static Vec Unit(Vec v) { return v*(1.f/(std::max)(1e-8f,v.Size())); }

    ArmAxes Turn(Vec r) const
    {
        const Vec f = Unit(Rotate(r,z));
        const Vec right = Unit(Rotate(r,y).Cross(f));
        return {right,f.Cross(right),f};
    }

    // Logarytm malego obrotu od tej bazy do celu. Ciecia obsluguje Step.
    Vec To(const ArmAxes& goal) const
    {
        const Vec s = (x.Cross(goal.x)+y.Cross(goal.y)+z.Cross(goal.z))*.5f;
        const float c = .5f*(x.Dot(goal.x)+y.Dot(goal.y)+z.Dot(goal.z)-1.f);
        const float n = s.Size();
        return n > 1e-6f ? s*(std::atan2(n,c)/n) : s;
    }
};

struct ArmMount
{
    // Wspolrzedne punktow szkieletu aktora w bazie oka. Zapasowy punkt
    // pozwala zachowac prowadzenie dla modeli bez obu obojczykow.
    Vec right{.15f,-.14f,-.10f}, left{-.15f,-.14f,-.10f};
    int source{};

    bool Valid() const
    {
        const float span = (right-left).Size();
        return source && span > .045f && span < .85f && right.Size() < .9f && left.Size() < .9f;
    }
};

struct ArmRoot
{
    ArmAxes axes{};
    Vec origin{};
    Vec Place(Vec point) const { return origin+axes.World(point); }
};

struct WorldArms
{
    ArmAxes axes{}, lastEye{};
    Vec angular{}, follow{};
    ArmMount neutral{}, support{};
    bool ready{};

    void Reset(const ArmAxes& eye, ArmMount mount)
    {
        axes = lastEye = eye;
        neutral = support = mount.Valid() ? mount : ArmMount{};
        angular = follow = {};
        ready = true;
    }

    void Step(float dt, const ArmAxes& eye, ArmMount mount, float mass)
    {
        if (!mount.Valid())
            mount = ArmMount{};
        if (!ready || dt > .1f || lastEye.z.Dot(eye.z) < .80f || lastEye.y.Dot(eye.y) < .80f)
        {
            Reset(eye,mount);
            return;
        }
        if (!(dt > 0.f))
            return;

        if (mount.source != neutral.source)
            neutral = mount;
        support = mount;
        // Podparcie dominujacej reki, drugi bark uczestniczy w przesunieciu tulowia.
        const Vec body = (mount.right-neutral.right)*.70f + (mount.left-neutral.left)*.30f;
        const Vec offset = (body*.20f).Limit(.007f);
        follow = follow+(offset-follow)*(1.f-std::exp(-dt*30.f));

        const float inertia = std::sqrt(3.5f/(std::clamp)(mass,1.5f,7.f));
        const Vec path = lastEye.To(eye);
        const int steps = (std::max)(1,static_cast<int>(std::ceil(dt*360.f)));
        const float h = dt/static_cast<float>(steps);
        for (int i=0; i<steps; ++i)
        {
            // Oko wyznacza cel. Integracja obraca poprzednia baze rak w swiecie.
            const float u = (static_cast<float>(i)+.5f)/static_cast<float>(steps);
            const ArmAxes target = lastEye.Turn(path*u);
            const Vec error = axes.To(target);
            const float load = (std::min)(1.f,error.Size()/.040f);
            const float freq = (21.f+16.f*load*load)*inertia;
            angular = angular + (error*(freq*freq)-angular*(2.f*freq))*h;
            axes = axes.Turn(angular*h);
            // Przy szybkim zwrocie zachowaj ograniczony kat i nie gromadz predkosci.
            const ArmAxes end = lastEye.Turn(path*(static_cast<float>(i+1)/static_cast<float>(steps)));
            const Vec excess = axes.To(end);
            const float distance = excess.Size();
            if (distance > .042f)
            {
                axes = axes.Turn(excess*(1.f-.042f/distance));
                angular = angular.Limit(.85f);
            }
        }
        lastEye = eye;
    }

    ArmRoot Root(const ArmAxes& eye, float blend) const
    {
        if (!ready || !(blend > 0.f))
            return {eye,{}};
        const ArmAxes basis = blend == 1.f ? axes : eye.Turn(eye.To(axes)*blend);
        // R = punkt podparcia w swiecie - obrocony lokalny punkt zawieszenia.
        // Poczatek ukladu swiata jest przesuniety do pozycji kamery przez OGSR.
        const Vec anchor = eye.World(support.right);
        return {basis,anchor-basis.World(support.right-follow*blend)};
    }
};
} // namespace romeohands
